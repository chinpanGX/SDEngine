#include <bit>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <optional>
#include <span>
#include <vector>

#include <doctest/doctest.h>

#include "Core/PhysicalCamera.h"
#include "RenderPipeline/AtmosphereLuts.h"
#include "RenderPipeline/DeferredTestFixture.h"
#include "RenderPipeline/Exposure.h"
#include "RenderPipeline/ParticleMaterialTestFixture.h"
#include "RenderPipeline/Particles/ParticleDraw.h"
#include "RenderPipeline/PostProcess/ExposureState.h"
#include "RenderPipeline/PostProcess/Overrides/Bloom.h"
#include "RenderPipeline/PostProcess/Overrides/DepthOfField.h"
#include "RenderPipeline/PostProcess/Overrides/ExposureOverride.h"
#include "RenderPipeline/PostProcess/Overrides/LensDistortion.h"
#include "RenderPipeline/PostProcess/Overrides/ScreenSpaceLensFlare.h"
#include "RenderPipeline/PostProcess/Overrides/Tonemapping.h"
#include "RenderPipeline/Toon/MToonMaterialGpu.h"
#include "RenderPipeline/UI/UiDrawList.h"
#include "RenderPipeline/Volume/VolumeInput.h"
#include "RenderPipeline/Volume/VolumeManager.h"
#include "RenderPipeline/Volume/VolumeProfile.h"
#include "RenderPipeline/Volume/VolumeStack.h"

// カメラの背景の色は、半透明の段の前に Scene Color へ書く。露出は掛けず、ポストプロセスは掛かる。
// 自動露出は、背景の色で塗った画素を数えない。
namespace
{
    using namespace SDEngine;
    using namespace SDEngine::RenderPipeline;
    using SDEngine::Tests::DeferredFixture;
    using SDEngine::Tests::DeferredFrame;
    using SDEngine::Tests::FloatImage;

    constexpr Float3 COLOR = {0.2f, 0.4f, 0.6f};
    constexpr Float3 BLACK = {0.0f, 0.0f, 0.0f};
    // 8 ビットの出力の 1 段。
    constexpr float STEP = 1.0f / 255.0f;
    // アルファ 0.4 のガラスと、白く飛ぶ強さで光る材質。
    constexpr const char* GLASS_GUID = "6a000000000000000000000000000c01";
    constexpr const char* EMISSION_GUID = "7b02000000000000000000000000000c";
    // 光らない灰色の材質。光が無いので、Scene Color は 0。
    constexpr const char* GRAY_GUID = "7b02000000000000000000000000000a";
    // アルファで重ねる、絵の無い粒の材質。
    constexpr const char* PARTICLE_GUID = "7b0200000000000000000000000002a5";

    enum class Background
    {
        // Solid Color。一様な黒の空があっても塗る。
        Solid,
        // Skybox で、空（太陽も一様な環境も）が無い。
        NoSky,
    };

    Camera MakeCamera()
    {
        Camera camera = Camera::LookAt({0, 0, -8}, {0, 0, 0}, {0, 1, 0});
        // 距離 8 で画面の半分が 8 になり、板（±4）が画面の中央の半分を覆う。
        camera.fov_y = std::numbers::pi_v<float> / 2.0f;
        return camera;
    }

    RenderScene MakeScene(Background background, Float3 color, AntiAliasingMode anti_aliasing = AntiAliasingMode::None)
    {
        RenderScene scene;
        const bool solid = background == Background::Solid;
        if (solid)
        {
            scene.uniform_environment = BLACK;
        }
        const Camera camera = MakeCamera();
        scene.camera = RenderCamera{.camera = camera,
                                    .previous_camera = camera,
                                    .anti_aliasing = anti_aliasing,
                                    .solid_background = solid,
                                    .background_color = color};
        return scene;
    }

    // 原点に、画面の中央の半分（64 x 64 なら 16 〜 48）を覆う薄い板を置く。
    void AddBoard(RenderScene& scene, const char* material, const Matrix4x4& world = MakeScaling({8.0f, 8.0f, 0.1f}))
    {
        scene.materials.push_back({.asset = Tests::MaterialFileRef(material)});
        RenderMeshItem item;
        item.world = world;
        item.previous_world = item.world;
        item.model = DeferredFixture::BUILTIN_MODEL;
        item.mesh = DeferredFixture::CUBE_MESH;
        item.material_first = static_cast<uint32_t>(scene.materials.size() - 1);
        item.material_count = 1;
        scene.meshes.push_back(item);
    }

    // Volume の設定。描くあいだ生かしておく。トーンマップは None にして、出力を Scene Color の符号化だけにする。
    struct Settings
    {
        VolumeProfile profile;
        VolumeStack stack;

        // limit_max は、Automatic の EV の上限。空なら既定の値のまま。
        Settings(ExposureMode mode, ExposureAdaptationMode adaptation, float compensation,
                 std::optional<float> limit_max = std::nullopt)
        {
            Exposure& exposure = this->profile.Add<Exposure>();
            if (limit_max)
            {
                exposure.limit_max.value = *limit_max;
                exposure.limit_max.override_state = true;
            }
            Tonemapping& tonemapping = this->profile.Add<Tonemapping>();
            tonemapping.mode.value = TonemappingMode::None;
            tonemapping.mode.override_state = true;
            exposure.mode.value = mode;
            exposure.mode.override_state = true;
            exposure.adaptation_mode.value = adaptation;
            exposure.adaptation_mode.override_state = true;
            exposure.compensation.value = compensation;
            exposure.compensation.override_state = true;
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

    // 板の上（画面の 32 x 8 のあたり。板とは重ならない）の細い板の置き方。
    Matrix4x4 MakeStripWorld()
    {
        return Multiply(MakeScaling({8.0f, 2.0f, 0.1f}), MakeTranslation({0.0f, 5.5f, 0.0f}));
    }

    void AddGlassStrip(RenderScene& scene)
    {
        AddBoard(scene, GLASS_GUID, MakeStripWorld());
    }

    Settings MakeFixed(float compensation = 0.0f)
    {
        return Settings(ExposureMode::Fixed, ExposureAdaptationMode::Fixed, compensation);
    }

    // Automatic の露出。Limit Max を上げて、カメラの EV100（約 14.6）が上限で切られないようにする。
    Settings MakeAutomatic(ExposureAdaptationMode adaptation, float compensation)
    {
        return Settings(ExposureMode::Automatic, adaptation, compensation, 20.0f);
    }

    DeferredFrame RenderFrames(DeferredFixture& fixture, const RenderScene& scene, int count)
    {
        DeferredFrame frame;
        for (int i = 0; i < count; ++i)
        {
            frame = fixture.Render(scene);
        }
        return frame;
    }

    float EncodeSrgb(float linear)
    {
        return linear <= 0.0031308f ? linear * 12.92f : 1.055f * std::pow(linear, 1.0f / 2.4f) - 0.055f;
    }

    float Channel(Float3 color, uint32_t channel)
    {
        return channel == 0 ? color.x : channel == 1 ? color.y : color.z;
    }

    // 画素の RGB が、expected と相対誤差 2% 以内か。
    bool IsNear(const FloatImage& image, uint32_t x, uint32_t y, Float3 expected)
    {
        for (uint32_t c = 0; c < 3; ++c)
        {
            const float value = Channel(expected, c);
            if (std::abs(image.At(x, y, c) - value) > value * 0.02f)
            {
                return false;
            }
        }
        return true;
    }

    // 出力の画素が、expected（リニア）を sRGB にした値と、2/255 以内か。
    bool IsNearEncoded(const FloatImage& image, uint32_t x, uint32_t y, Float3 expected)
    {
        for (uint32_t c = 0; c < 3; ++c)
        {
            if (std::abs(image.At(x, y, c) - EncodeSrgb(Channel(expected, c))) > 2.0f * STEP)
            {
                return false;
            }
        }
        return true;
    }

    // 画面の中央に、色を出さない（黒の）半透明の物を置いた scene を、最初のフレームから 6 フレーム描く。
    // 中央の画素は、背景の remain 倍だけでできている。その成分と、物の外の背景が、どのフレームも同じ色か。
    void CheckBackgroundUnderBlack(DeferredFixture& fixture, const RenderScene& scene, float remain)
    {
        const Float3 under = {COLOR.x * remain, COLOR.y * remain, COLOR.z * remain};
        for (int frame = 0; frame < 6; ++frame)
        {
            CAPTURE(frame);
            const FloatImage output = fixture.Render(scene).output;
            CAPTURE(output.At(32, 32, 0) * 255.0f);
            CAPTURE(output.At(32, 32, 1) * 255.0f);
            CAPTURE(output.At(32, 32, 2) * 255.0f);
            CHECK(IsNearEncoded(output, 32, 32, under));
            CHECK(IsNearEncoded(output, 4, 32, COLOR));
        }
        CHECK(fixture.GetDebugMessageCount() == 0);
    }

    // 白く飛んだ画素（3 色とも 254/255 以上）の数。
    uint32_t CountWhitePixels(const FloatImage& image, uint32_t size)
    {
        uint32_t count = 0;
        for (uint32_t y = 0; y < size; ++y)
        {
            for (uint32_t x = 0; x < size; ++x)
            {
                if (image.At(x, y, 0) >= 254.0f * STEP && image.At(x, y, 1) >= 254.0f * STEP &&
                    image.At(x, y, 2) >= 254.0f * STEP)
                {
                    ++count;
                }
            }
        }
        return count;
    }

    uint32_t ReadWord(const std::vector<uint32_t>& words, uint32_t offset)
    {
        return words[offset / sizeof(uint32_t)];
    }

    uint64_t SumDisplayBins(const std::vector<uint32_t>& words)
    {
        uint64_t total = 0;
        for (uint32_t i = 0; i < EXPOSURE_HISTOGRAM_BIN_COUNT; ++i)
        {
            total += ReadWord(words, EXPOSURE_OFFSET_DISPLAY_BINS + i * sizeof(uint32_t));
        }
        return total;
    }

    float ToFloat(uint32_t bits)
    {
        return std::bit_cast<float>(bits);
    }
}

TEST_CASE("background fill: keeps the color at any exposure")
{
    for (const Background background : {Background::Solid, Background::NoSky})
    {
        for (const float compensation : {0.0f, 3.0f})
        {
            CAPTURE(static_cast<int>(background));
            CAPTURE(compensation);
            DeferredFixture fixture(64, 64);
            Settings settings = MakeFixed(compensation);
            settings.Apply(fixture);
            const DeferredFrame frame = RenderFrames(fixture, MakeScene(background, COLOR), 3);
            CHECK(IsNear(frame.scene_color, 32, 32, COLOR));
            CHECK(IsNear(frame.scene_color, 0, 63, COLOR));
            CHECK(IsNearEncoded(frame.output, 32, 32, COLOR));
            CHECK(IsNearEncoded(frame.output, 0, 63, COLOR));
            CHECK(fixture.GetDebugMessageCount() == 0);
        }
    }
}

TEST_CASE("background fill: glass is visible over the background")
{
    for (const Background background : {Background::Solid, Background::NoSky})
    {
        CAPTURE(static_cast<int>(background));
        DeferredFixture fixture(64, 64);
        Settings settings = MakeFixed();
        settings.Apply(fixture);
        RenderScene scene = MakeScene(background, COLOR);
        AddBoard(scene, GLASS_GUID);
        const DeferredFrame frame = RenderFrames(fixture, scene, 3);
        // 光が無いのでガラスの色は 0。アルファ 0.4 の下に、背景が 0.6 倍で残る。
        CHECK(IsNear(frame.scene_color, 32, 32, {COLOR.x * 0.6f, COLOR.y * 0.6f, COLOR.z * 0.6f}));
        CHECK(IsNear(frame.scene_color, 4, 32, COLOR));
        for (uint32_t c = 0; c < 3; ++c)
        {
            CAPTURE(c);
            CHECK(std::abs(frame.output.At(32, 32, c) - frame.output.At(4, 32, c)) >= 10.0f * STEP);
        }
        CHECK(fixture.GetDebugMessageCount() == 0);
    }
}

TEST_CASE("background fill: opaque pixels are not painted")
{
    std::vector<FloatImage> images;
    for (const Float3 color : {COLOR, BLACK})
    {
        DeferredFixture fixture(64, 64);
        Settings settings = MakeFixed();
        settings.Apply(fixture);
        RenderScene scene = MakeScene(Background::Solid, color);
        AddBoard(scene, EMISSION_GUID);
        images.push_back(RenderFrames(fixture, scene, 3).scene_color);
        CHECK(fixture.GetDebugMessageCount() == 0);
    }
    for (uint32_t c = 0; c < 3; ++c)
    {
        CAPTURE(c);
        CHECK(images[0].At(32, 32, c) > 0.0f);
        CHECK(images[0].At(32, 32, c) == images[1].At(32, 32, c));
    }
}

TEST_CASE("background fill: lens distortion leaves no gap")
{
    for (const float intensity : {0.5f, -0.5f})
    {
        CAPTURE(intensity);
        DeferredFixture fixture(256, 256);
        Settings settings = MakeFixed();
        LensDistortion& distortion = settings.profile.Add<LensDistortion>();
        distortion.intensity.value = intensity;
        distortion.intensity.override_state = true;
        settings.Apply(fixture);
        RenderScene scene = MakeScene(Background::Solid, COLOR);
        AddBoard(scene, EMISSION_GUID);
        const FloatImage output = RenderFrames(fixture, scene, 3).output;
        // 板は白、背景は COLOR。境目に、どちらよりも暗い画素が無いこと。
        uint32_t dark = 0;
        for (uint32_t y = 0; y < output.height; ++y)
        {
            for (uint32_t x = 0; x < output.width; ++x)
            {
                for (uint32_t c = 0; c < 3; ++c)
                {
                    if (output.At(x, y, c) < EncodeSrgb(Channel(COLOR, c)) - 2.0f * STEP)
                    {
                        ++dark;
                    }
                }
            }
        }
        CHECK(dark == 0);
        CHECK(output.At(128, 128, 0) >= 1.0f - STEP);
        CHECK(IsNearEncoded(output, 128, 4, COLOR));
        CHECK(fixture.GetDebugMessageCount() == 0);
    }
}

TEST_CASE("background fill: taa keeps the background")
{
    DeferredFixture fixture(64, 64);
    Settings settings = MakeFixed();
    settings.Apply(fixture);
    RenderScene scene = MakeScene(Background::Solid, COLOR, AntiAliasingMode::TemporalAntiAliasing);
    AddBoard(scene, EMISSION_GUID);
    for (int frame = 0; frame < 8; ++frame)
    {
        CAPTURE(frame);
        const FloatImage output = fixture.Render(scene).output;
        CHECK(IsNearEncoded(output, 4, 32, COLOR));
    }
    CHECK(fixture.GetDebugMessageCount() == 0);
}

// Automatic は、照明が掛けた露出と、そのフレームで決めた露出の比を Uber が掛ける。最初のフレームと、適応の途中は
// 比が 1 でない。背景の色は露出を掛けずに書くので、この比も掛からない。
TEST_CASE("background fill: automatic exposure keeps the color from the first frame")
{
    for (const AntiAliasingMode anti_aliasing : {AntiAliasingMode::None, AntiAliasingMode::TemporalAntiAliasing})
    {
        for (const ExposureAdaptationMode adaptation :
             {ExposureAdaptationMode::Fixed, ExposureAdaptationMode::Progressive})
        {
            for (const bool board : {false, true})
            {
                CAPTURE(static_cast<int>(anti_aliasing));
                CAPTURE(static_cast<int>(adaptation));
                CAPTURE(board);
                DeferredFixture fixture(64, 64);
                Settings settings = MakeAutomatic(adaptation, 1.0f);
                settings.Apply(fixture);
                RenderScene scene = MakeScene(Background::Solid, COLOR, anti_aliasing);
                if (board)
                {
                    AddBoard(scene, EMISSION_GUID);
                }
                for (int frame = 0; frame < 6; ++frame)
                {
                    CAPTURE(frame);
                    const FloatImage output = fixture.Render(scene).output;
                    CAPTURE(output.At(4, 32, 0) * 255.0f);
                    CAPTURE(output.At(4, 32, 1) * 255.0f);
                    CAPTURE(output.At(4, 32, 2) * 255.0f);
                    CHECK(IsNearEncoded(output, 4, 32, COLOR));
                    if (!board)
                    {
                        CHECK(IsNearEncoded(output, 32, 32, COLOR));
                    }
                }
                CHECK(fixture.GetDebugMessageCount() == 0);
            }
        }
    }
}

// 光が無いので、ガラス（アルファ 0.4）の色は 0。ガラスの下の画素は、背景の 0.6 倍だけでできている。
// この成分にも、露出の比は掛からない。
TEST_CASE("background fill: automatic exposure keeps the background under glass from the first frame")
{
    const Float3 under = {COLOR.x * 0.6f, COLOR.y * 0.6f, COLOR.z * 0.6f};
    for (const ExposureAdaptationMode adaptation : {ExposureAdaptationMode::Fixed, ExposureAdaptationMode::Progressive})
    {
        CAPTURE(static_cast<int>(adaptation));
        DeferredFixture fixture(64, 64);
        Settings settings = MakeAutomatic(adaptation, 1.0f);
        settings.Apply(fixture);
        RenderScene scene = MakeScene(Background::Solid, COLOR);
        AddBoard(scene, GLASS_GUID);
        for (int frame = 0; frame < 6; ++frame)
        {
            CAPTURE(frame);
            const FloatImage output = fixture.Render(scene).output;
            CAPTURE(output.At(32, 32, 0) * 255.0f);
            CAPTURE(output.At(32, 32, 1) * 255.0f);
            CAPTURE(output.At(32, 32, 2) * 255.0f);
            CHECK(IsNearEncoded(output, 32, 32, under));
            CHECK(IsNearEncoded(output, 4, 32, COLOR));
        }
        CHECK(fixture.GetDebugMessageCount() == 0);
    }
}

// Bokeh の被写界深度で、背景のぼけの直径が 2〜4 テクセルになる設定（64 x 64、F5.6、50 mm、ピント 0.6 m で約 2.6）。
// ぼけの合成が背景の値を変えても、最初のフレームと落ち着いたあとの色は同じ。
TEST_CASE("background fill: automatic exposure keeps the background through bokeh depth of field")
{
    for (const bool board : {false, true})
    {
        CAPTURE(board);
        DeferredFixture fixture(64, 64);
        Settings settings = MakeAutomatic(ExposureAdaptationMode::Fixed, 1.0f);
        DepthOfField& depth_of_field = settings.profile.Add<DepthOfField>();
        depth_of_field.mode.value = DepthOfFieldMode::Bokeh;
        depth_of_field.mode.override_state = true;
        depth_of_field.focus_distance.value = 0.6f;
        depth_of_field.focus_distance.override_state = true;
        settings.Apply(fixture);
        RenderScene scene = MakeScene(Background::Solid, COLOR);
        if (board)
        {
            AddBoard(scene, EMISSION_GUID);
        }
        const FloatImage first = fixture.Render(scene).output;
        const FloatImage settled = RenderFrames(fixture, scene, 6).output;
        for (uint32_t c = 0; c < 3; ++c)
        {
            CAPTURE(c);
            CAPTURE(first.At(4, 32, c) * 255.0f);
            CAPTURE(settled.At(4, 32, c) * 255.0f);
            CHECK(settled.At(4, 32, c) >= 10.0f * STEP);
            CHECK(std::abs(first.At(4, 32, c) - settled.At(4, 32, c)) <= 2.0f * STEP);
        }
        CHECK(fixture.GetDebugMessageCount() == 0);
    }
}

// 履歴を捨てると、露出のバッファが 0 に戻り、次のフレームは最初のフレームと同じ状態になる。
// そのあと Compensation を変えて、露出が動いている途中（比が 1 でない）も見る。
TEST_CASE("background fill: automatic exposure keeps the color after a reset and while adapting")
{
    for (const bool board : {false, true})
    {
        CAPTURE(board);
        DeferredFixture fixture(64, 64);
        Settings settings = MakeAutomatic(ExposureAdaptationMode::Progressive, 1.0f);
        settings.Apply(fixture);
        RenderScene scene = MakeScene(Background::Solid, COLOR);
        const Float3 under = {COLOR.x * 0.6f, COLOR.y * 0.6f, COLOR.z * 0.6f};
        AddGlassStrip(scene);
        if (board)
        {
            AddBoard(scene, GLASS_GUID);
            AddBoard(scene, EMISSION_GUID);
        }
        (void)RenderFrames(fixture, scene, 3);
        fixture.DiscardHistory();
        for (int frame = 0; frame < 3; ++frame)
        {
            CAPTURE(frame);
            const FloatImage output = fixture.Render(scene).output;
            CHECK(IsNearEncoded(output, 4, 32, COLOR));
            CHECK(IsNearEncoded(output, 32, 8, under));
        }
        const uint32_t before = ReadWord(fixture.ReadExposureWords(), EXPOSURE_OFFSET_EV);

        Settings brighter = MakeAutomatic(ExposureAdaptationMode::Progressive, 4.0f);
        brighter.Apply(fixture);
        for (int frame = 0; frame < 4; ++frame)
        {
            CAPTURE(frame);
            const FloatImage output = fixture.Render(scene).output;
            CHECK(IsNearEncoded(output, 4, 32, COLOR));
            // ガラスだけが重なった背景（アルファ 0.4 の下に、背景が 0.6 倍で残る）。
            CHECK(IsNearEncoded(output, 32, 8, under));
        }
        if (board)
        {
            // 板があるときは、露出が実際に動いている。
            CHECK(ReadWord(fixture.ReadExposureWords(), EXPOSURE_OFFSET_EV) != before);
        }
        CHECK(fixture.GetDebugMessageCount() == 0);
    }
}

// Bloom のしきい値（既定の 0.9）は、背景の色より明るい。最初のフレームは、照明が掛けた露出が 1 で、Scene Color の
// 背景の値が大きくなる。しきい値を同じ尺度に直さないと、背景がそのまま Bloom に入って明るくなる。
TEST_CASE("background fill: automatic exposure keeps the background out of bloom from the first frame")
{
    for (const bool board : {false, true})
    {
        CAPTURE(board);
        DeferredFixture fixture(64, 64);
        Settings settings = MakeAutomatic(ExposureAdaptationMode::Fixed, 1.0f);
        Bloom& bloom = settings.profile.Add<Bloom>();
        bloom.intensity.value = 0.5f;
        bloom.intensity.override_state = true;
        settings.Apply(fixture);
        RenderScene scene = MakeScene(Background::Solid, COLOR);
        if (board)
        {
            AddBoard(scene, GLASS_GUID);
        }
        const FloatImage first = fixture.Render(scene).output;
        const FloatImage settled = RenderFrames(fixture, scene, 6).output;
        CHECK(IsNearEncoded(settled, 4, 32, COLOR));
        for (uint32_t c = 0; c < 3; ++c)
        {
            CAPTURE(c);
            CAPTURE(first.At(4, 32, c) * 255.0f);
            CAPTURE(settled.At(4, 32, c) * 255.0f);
            CHECK(std::abs(first.At(4, 32, c) - settled.At(4, 32, c)) <= 2.0f * STEP);
            CHECK(std::abs(first.At(32, 32, c) - settled.At(32, 32, c)) <= 2.0f * STEP);
        }
        CHECK(fixture.GetDebugMessageCount() == 0);
    }
}

// 色が黒で、アルファ 0.5 の粒。粒の下の画素は、背景の 0.5 倍だけでできている。
TEST_CASE("background fill: automatic exposure keeps the background under a particle from the first frame")
{
    DeferredFixture fixture(64, 64);
    Settings settings = MakeAutomatic(ExposureAdaptationMode::Fixed, 1.0f);
    settings.Apply(fixture);
    RenderScene scene = MakeScene(Background::Solid, COLOR);
    ParticleDrawData particle;
    particle.position = {0.0f, 0.0f, 0.0f};
    particle.width = 8.0f;
    particle.height = 8.0f;
    particle.color = {0.0f, 0.0f, 0.0f, 0.5f};
    ParticleBatch batch;
    batch.first_particle = 0;
    batch.particle_count = 1;
    batch.material = Tests::MaterialFileRef(PARTICLE_GUID);
    batch.max_screen_size = 1.0f;
    batch.center = particle.position;
    scene.particles.push_back(particle);
    scene.particle_batches.push_back(batch);
    CheckBackgroundUnderBlack(fixture, scene, 0.5f);
}

// 色が黒で、アルファ 0.5 の Image を置いた World Space の Canvas（画面の 16〜48 px）。
TEST_CASE("background fill: automatic exposure keeps the background under world space ui from the first frame")
{
    DeferredFixture fixture(64, 64);
    Settings settings = MakeAutomatic(ExposureAdaptationMode::Fixed, 1.0f);
    settings.Apply(fixture);
    const RenderScene scene = MakeScene(Background::Solid, COLOR);
    UiDrawList ui;
    UiWorldCanvasItem canvas;
    // 100 x 100 px の Canvas を、原点に 8 x 8 の大きさで置く。Canvas の px は Y が下向きなので、Y の拡大を負にする。
    canvas.pixel_to_world = Multiply(MakeTranslation({-50.0f, -50.0f, 0.0f}), MakeScaling({0.08f, -0.08f, 0.08f}));
    canvas.center = {0.0f, 0.0f, 0.0f};
    canvas.first = 0;
    canvas.count = 1;
    ui.world_canvases.push_back(canvas);
    UiImageItem image;
    image.rect_size = {100.0f, 100.0f};
    image.to_pixel = {.x_axis = {1.0f, 0.0f}, .y_axis = {0.0f, -1.0f}, .origin = {0.0f, 100.0f}};
    image.color = {0.0f, 0.0f, 0.0f, 0.5f};
    ui.world_order.push_back({.kind = UiDrawKind::Image, .index = 0});
    ui.world_images.push_back(image);
    fixture.ui = &ui;
    CheckBackgroundUnderBlack(fixture, scene, 0.5f);
}

// 深度を書く MToon の半透明（色が黒で、アルファ 0.5）。物の深度が入っても、下の背景の成分は同じに扱う。
TEST_CASE("background fill: automatic exposure keeps the background under mtoon with depth write from the first frame")
{
    DeferredFixture fixture(64, 64);
    Settings settings = MakeAutomatic(ExposureAdaptationMode::Fixed, 1.0f);
    settings.Apply(fixture);
    MToonMaterialGpu toon;
    toon.base_color = {0.0f, 0.0f, 0.0f, 0.5f};
    toon.blend = true;
    toon.transparent_with_z_write = true;
    const uint32_t toon_index = fixture.AddToonMaterial(toon);
    RenderScene scene = MakeScene(Background::Solid, COLOR);
    scene.materials.push_back({.model = DeferredFixture::BUILTIN_MODEL, .material = toon_index, .mtoon = true});
    RenderMeshItem item;
    item.world = MakeScaling({8.0f, 8.0f, 0.1f});
    item.previous_world = item.world;
    item.model = DeferredFixture::BUILTIN_MODEL;
    item.mesh = DeferredFixture::CUBE_MESH;
    item.material_first = 0;
    item.material_count = 1;
    scene.meshes.push_back(item);
    CheckBackgroundUnderBlack(fixture, scene, 0.5f);
}

// Lens Flare のストリークは、Bloom の段をしきい値と比べる。Bloom のしきい値を下げて背景を Bloom に入れ、
// ストリークのしきい値（既定の 0.25）が、最初のフレームと落ち着いたあとで同じ量を残すかを見る。
TEST_CASE("background fill: automatic exposure keeps lens flare streaks the same from the first frame")
{
    DeferredFixture fixture(64, 64);
    Settings settings = MakeAutomatic(ExposureAdaptationMode::Fixed, 1.0f);
    Bloom& bloom = settings.profile.Add<Bloom>();
    bloom.intensity.value = 0.5f;
    bloom.intensity.override_state = true;
    bloom.threshold.value = 0.1f;
    bloom.threshold.override_state = true;
    ScreenSpaceLensFlare& flare = settings.profile.Add<ScreenSpaceLensFlare>();
    flare.intensity.value = 1.0f;
    flare.intensity.override_state = true;
    flare.streaks_intensity.value = 1.0f;
    flare.streaks_intensity.override_state = true;
    settings.Apply(fixture);
    const RenderScene scene = MakeScene(Background::Solid, COLOR);
    const FloatImage first = fixture.Render(scene).output;
    const FloatImage settled = RenderFrames(fixture, scene, 6).output;
    for (const uint32_t x : {4u, 32u})
    {
        for (uint32_t c = 0; c < 3; ++c)
        {
            CAPTURE(x);
            CAPTURE(c);
            CAPTURE(first.At(x, 32, c) * 255.0f);
            CAPTURE(settled.At(x, 32, c) * 255.0f);
            CHECK(std::abs(first.At(x, 32, c) - settled.At(x, 32, c)) <= 2.0f * STEP);
        }
    }
    CHECK(fixture.GetDebugMessageCount() == 0);
}

// 太陽の円盤の画素は、Scene Color（半精度）に入らない明るさになる。露出の比が 1 でないフレームでも、
// Bloom の上限が有限に戻すこと。太陽から離れた画素が、落ち着いたあとと大きく違わないかで見る。
// 無限大が Bloom に入ると、画面の全体が白か黒になるため。
// 半精度に入らない値を、無限大でなく上限の値で書く GPU では、上限を外してもこのテストは落ちない。
// 画面を 65 x 65 にして、中央の画素の中心を太陽の向きに合わせる。
TEST_CASE("background fill: bloom stays finite with the sun in view while the exposure ratio is not one")
{
    DeferredFixture fixture(65, 65);
    Settings settings = MakeAutomatic(ExposureAdaptationMode::Fixed, 1.0f);
    Bloom& bloom = settings.profile.Add<Bloom>();
    bloom.intensity.value = 0.02f;
    bloom.intensity.override_state = true;
    settings.Apply(fixture);
    RenderScene scene = MakeScene(Background::NoSky, COLOR);
    const float diagonal = std::numbers::sqrt2_v<float> / 2.0f;
    scene.sun = RenderSun{.to_light = {0.0f, diagonal, diagonal}, .color = {1.0f, 1.0f, 1.0f}, .intensity = 100000.0f};
    Camera camera = Camera::LookAt({0, 0, 0}, {0, 8, 8}, {0, 1, 0});
    camera.fov_y = std::numbers::pi_v<float> / 2.0f;
    scene.camera->camera = camera;
    scene.camera->previous_camera = camera;

    const DeferredFrame first_frame = fixture.Render(scene);
    // 太陽の円盤が中央の画素に入っていて、半精度に入らない明るさになっている。
    CAPTURE(first_frame.scene_color.At(32, 32, 0));
    CHECK(first_frame.scene_color.At(32, 32, 0) > 60000.0f);
    const FloatImage first = first_frame.output;
    const FloatImage settled = RenderFrames(fixture, scene, 8).output;
    // Compensation を下げると、露出が下がる向きに比が 1 から外れる（上限に掛ける倍率が 1 を超える）。
    Settings darker = MakeAutomatic(ExposureAdaptationMode::Fixed, -1.0f);
    Bloom& darker_bloom = darker.profile.Add<Bloom>();
    darker_bloom.intensity.value = 0.02f;
    darker_bloom.intensity.override_state = true;
    darker.Apply(fixture);
    const FloatImage changed = fixture.Render(scene).output;
    const FloatImage changed_settled = RenderFrames(fixture, scene, 8).output;
    // Bloom に無限大が入ると、Bloom が届く範囲の全部が白く飛ぶ。上限が効いていれば、比が 1 でないフレームの
    // 太陽のにじみは、落ち着いたあとより広くならない。
    const uint32_t first_white = CountWhitePixels(first, 65);
    const uint32_t settled_white = CountWhitePixels(settled, 65);
    const uint32_t changed_white = CountWhitePixels(changed, 65);
    const uint32_t changed_settled_white = CountWhitePixels(changed_settled, 65);
    CAPTURE(first_white);
    CAPTURE(settled_white);
    CAPTURE(changed_white);
    CAPTURE(changed_settled_white);
    CHECK(first_white <= settled_white + 4);
    CHECK(changed_white <= changed_settled_white + 4);
    for (const uint32_t y : {4u, 60u})
    {
        for (uint32_t c = 0; c < 3; ++c)
        {
            CAPTURE(y);
            CAPTURE(c);
            CAPTURE(first.At(4, y, c) * 255.0f);
            CAPTURE(settled.At(4, y, c) * 255.0f);
            CAPTURE(changed.At(4, y, c) * 255.0f);
            CAPTURE(changed_settled.At(4, y, c) * 255.0f);
            CHECK(std::abs(first.At(4, y, c) - settled.At(4, y, c)) <= 16.0f * STEP);
            CHECK(std::abs(changed.At(4, y, c) - changed_settled.At(4, y, c)) <= 16.0f * STEP);
        }
    }
    CHECK(fixture.GetDebugMessageCount() == 0);
}

// 不透明の物を描くパス（Deferred Lighting と MToon）は、Scene Color のアルファに 0 を書く。1 のままだと、背景の色の
// 補正が物の画素にも足される。光る板で露出を上げ（比を 1 から外し）、光らない細い板の画素が、背景の色を変えても
// 同じかを見る。
TEST_CASE("background fill: opaque pixels do not take the background correction on the first frame")
{
    for (const bool mtoon : {false, true})
    {
        CAPTURE(mtoon);
        std::vector<FloatImage> outputs;
        for (const Float3 color : {COLOR, BLACK})
        {
            DeferredFixture fixture(64, 64);
            Settings settings = MakeAutomatic(ExposureAdaptationMode::Fixed, 1.0f);
            settings.Apply(fixture);
            RenderScene scene = MakeScene(Background::Solid, color);
            AddBoard(scene, EMISSION_GUID);
            if (mtoon)
            {
                MToonMaterialGpu toon;
                toon.base_color = {0.0f, 0.0f, 0.0f, 1.0f};
                const uint32_t toon_index = fixture.AddToonMaterial(toon);
                scene.materials.push_back(
                    {.model = DeferredFixture::BUILTIN_MODEL, .material = toon_index, .mtoon = true});
                RenderMeshItem item;
                item.world = MakeStripWorld();
                item.previous_world = item.world;
                item.model = DeferredFixture::BUILTIN_MODEL;
                item.mesh = DeferredFixture::CUBE_MESH;
                item.material_first = static_cast<uint32_t>(scene.materials.size() - 1);
                item.material_count = 1;
                scene.meshes.push_back(item);
            }
            else
            {
                AddBoard(scene, GRAY_GUID, MakeStripWorld());
            }
            outputs.push_back(fixture.Render(scene).output);
            CHECK(fixture.GetDebugMessageCount() == 0);
        }
        for (uint32_t c = 0; c < 3; ++c)
        {
            CAPTURE(c);
            CAPTURE(outputs[0].At(32, 8, c) * 255.0f);
            CAPTURE(outputs[1].At(32, 8, c) * 255.0f);
            CHECK(std::abs(outputs[0].At(32, 8, c) - outputs[1].At(32, 8, c)) <= STEP);
            // 背景の画素は、色のとおりに違う（細い板の外を見ていないことの確認）。
            CHECK(std::abs(outputs[0].At(4, 32, c) - outputs[1].At(4, 32, c)) >= 10.0f * STEP);
        }
    }
}

TEST_CASE("background fill: reflection probe ignores it")
{
    std::vector<std::vector<float>> cubes;
    for (const bool solid : {true, false})
    {
        DeferredFixture fixture(64, 64);
        RenderScene scene;
        scene.uniform_environment = Float3{1.0f, 1.0f, 1.0f};
        scene.camera = RenderCamera{.camera = MakeCamera(), .solid_background = solid, .background_color = COLOR};
        scene.reflection_probes.push_back(
            {.box_center = {0, 0, 0}, .box_size = {40, 40, 40}, .capture_position = {0, 0, 0}});
        (void)fixture.Render(scene);
        cubes.push_back(fixture.ReadProbeCube(EnvironmentSizes::CUBE_TEXELS));
        CHECK(fixture.GetDebugMessageCount() == 0);
    }
    REQUIRE(cubes[0].size() == size_t{EnvironmentSizes::CUBE_TEXELS} * 4);
    // 撮影が空を写していること（0 どうしの比べにしない）。
    CHECK(cubes[1][0] > 0.0f);
    CHECK(cubes[0] == cubes[1]);
}

TEST_CASE("background fill: no camera paints nothing")
{
    DeferredFixture fixture(64, 64);
    const RenderScene scene;
    const Tests::FixtureView view = {.camera = MakeCamera(), .width = 64, .height = 64};
    const std::vector<DeferredFrame> frames = fixture.RenderViews(scene, std::span<const Tests::FixtureView>(&view, 1));
    REQUIRE(frames.size() == 1);
    for (uint32_t c = 0; c < 3; ++c)
    {
        CAPTURE(c);
        CHECK(frames[0].scene_color.At(32, 32, c) == 0.0f);
    }
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("background fill: metering ignores the background")
{
    std::vector<uint32_t> evs;
    for (const Float3 color : {COLOR, BLACK})
    {
        DeferredFixture fixture(64, 64);
        Settings settings = MakeAutomatic(ExposureAdaptationMode::Fixed, 0.0f);
        settings.Apply(fixture);
        RenderScene scene = MakeScene(Background::Solid, color);
        AddBoard(scene, EMISSION_GUID);
        (void)RenderFrames(fixture, scene, 3);
        const std::vector<uint32_t> words = fixture.ReadExposureWords();
        CHECK(SumDisplayBins(words) > 0);
        evs.push_back(ReadWord(words, EXPOSURE_OFFSET_EV));
        CHECK(fixture.GetDebugMessageCount() == 0);
    }
    CHECK(evs[0] == evs[1]);
}

TEST_CASE("background fill: exposure holds when only the background is visible")
{
    for (const ExposureAdaptationMode adaptation : {ExposureAdaptationMode::Fixed, ExposureAdaptationMode::Progressive})
    {
        CAPTURE(static_cast<int>(adaptation));
        DeferredFixture fixture(64, 64);
        Settings settings = MakeAutomatic(adaptation, 1.0f);
        settings.Apply(fixture);
        RenderScene scene = MakeScene(Background::Solid, COLOR);
        AddBoard(scene, EMISSION_GUID);
        (void)RenderFrames(fixture, scene, 3);
        const std::vector<uint32_t> before = fixture.ReadExposureWords();
        CHECK(SumDisplayBins(before) > 0);
        const uint32_t ev = ReadWord(before, EXPOSURE_OFFSET_EV);

        scene.meshes.clear();
        scene.materials.clear();
        (void)RenderFrames(fixture, scene, 10);
        const std::vector<uint32_t> after = fixture.ReadExposureWords();
        CHECK(SumDisplayBins(after) == 0);
        CHECK(ReadWord(after, EXPOSURE_OFFSET_EV) == ev);
        CHECK(ReadWord(after, EXPOSURE_OFFSET_TARGET_EV) == ev);
        CHECK(fixture.GetDebugMessageCount() == 0);
    }
}

TEST_CASE("background fill: exposure starts from the camera when only the background is visible")
{
    DeferredFixture fixture(64, 64);
    Settings settings = MakeAutomatic(ExposureAdaptationMode::Progressive, 1.0f);
    settings.Apply(fixture);
    const RenderScene scene = MakeScene(Background::Solid, COLOR);
    (void)fixture.Render(scene);
    const uint32_t first = ReadWord(fixture.ReadExposureWords(), EXPOSURE_OFFSET_EV);
    const float camera_ev = ComputeEv100(DEFAULT_CAMERA_APERTURE, DEFAULT_CAMERA_SHUTTER_SPEED, DEFAULT_CAMERA_ISO);
    CHECK(std::abs(ToFloat(first) - (camera_ev - 1.0f)) <= 0.001f);

    (void)RenderFrames(fixture, scene, 10);
    const std::vector<uint32_t> words = fixture.ReadExposureWords();
    CHECK(SumDisplayBins(words) == 0);
    CHECK(ReadWord(words, EXPOSURE_OFFSET_EV) == first);
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("background fill: sky is not replaced")
{
    std::vector<FloatImage> images;
    for (const Float3 color : {COLOR, BLACK})
    {
        DeferredFixture fixture(64, 64);
        Settings settings = MakeFixed();
        settings.Apply(fixture);
        RenderScene scene = MakeScene(Background::NoSky, color);
        scene.uniform_environment = Float3{1.0f, 1.0f, 1.0f};
        images.push_back(RenderFrames(fixture, scene, 3).scene_color);
        CHECK(fixture.GetDebugMessageCount() == 0);
    }
    CHECK(images[0].At(32, 32, 0) > 0.0f);
    CHECK(images[0].values == images[1].values);
}
