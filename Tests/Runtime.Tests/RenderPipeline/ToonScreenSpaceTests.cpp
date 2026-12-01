#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/RenderPipelineAssetDesc.h"
#include "Core/Guid.h"
#include "Core/Math.h"
#include "RenderPipeline/AntiAliasingMode.h"
#include "RenderPipeline/Camera.h"
#include "RenderPipeline/Debug/DrawMode.h"
#include "RenderPipeline/RenderScene.h"
#include "RenderPipeline/ScreenSpace/ScreenSpaceAmbientOcclusion.h"
#include "RenderPipeline/ScreenSpace/ScreenSpaceReflection.h"
#include "RenderPipeline/Toon/MToonMaterialGpu.h"
#include "RenderPipeline/Toon/ToonRenderFeature.h"
#include "RenderPipeline/Volume/VolumeInput.h"
#include "RenderPipeline/Volume/VolumeManager.h"
#include "RenderPipeline/Volume/VolumeProfile.h"
#include "RenderPipeline/Volume/VolumeStack.h"

#include "DeferredTestFixture.h"

// トゥーンの画素に SSAO と SSR を掛けるかを、Render Pipeline Asset の設定で切り替えられること。
// AA は None で描く（TAA の履歴が無くても、SSR は前のフレームの色を使う）。

namespace
{
    using namespace SDEngine;
    using namespace SDEngine::RenderPipeline;
    using SDEngine::Tests::DeferredFixture;

    constexpr uint32_t TARGET_SIZE = 256;
    // 1 フレーム目は前のフレームの色が無いので SSR を足さない。2 フレーム目で比べる。
    constexpr uint32_t FRAMES = 2;
    // EV100 = 0 の露出（f/1、1 秒、ISO 100）。
    constexpr float TEST_APERTURE = 1.0f;
    constexpr float TEST_SHUTTER_SPEED = 1.0f;
    constexpr float TEST_ISO = 100.0f;

    template <typename T, typename P> void Set(P& parameter, T value)
    {
        parameter.value = value;
        parameter.override_state = true;
    }

    // SSAO と SSR を有効にしたグローバルの Volume 1 つの VolumeStack。
    class ScreenSpaceVolume
    {
      public:
        // reflection が false なら SSAO だけを有効にする（SSR の有無で比べる）。
        explicit ScreenSpaceVolume(bool reflection = true)
        {
            Set(this->profile.Add<ScreenSpaceAmbientOcclusion>().intensity, 1.0f);
            if (reflection)
            {
                Set(this->profile.Add<ScreenSpaceReflection>().mode, ScreenSpaceReflectionMode::OpaquesOnly);
            }
            VolumeInput input;
            input.mode = VolumeMode::Global;
            input.profile = &this->profile;
            input.weight = 1.0f;
            const std::array<VolumeInput, 1> volumes{input};
            this->manager.Update(this->stack, volumes, Vector3{0.0f, 0.0f, 0.0f}, LayerMask{});
        }

        VolumeProfile profile;
        VolumeManager manager;
        VolumeStack stack;
    };

    RenderMeshItem MakeItem(const Float3& scale, const Float3& position, uint32_t mesh, uint32_t material)
    {
        RenderMeshItem item;
        item.world = Multiply(MakeScaling(scale), MakeTranslation(position));
        item.previous_world = item.world;
        item.model = DeferredFixture::BUILTIN_MODEL;
        item.mesh = mesh;
        item.material_first = material;
        item.material_count = 1;
        return item;
    }

    // 滑らかな床の上に、トゥーンの球と、それに接する箱を置く（接したところがくぼみになる）。
    RenderScene MakeScene(uint32_t toon_index)
    {
        const Camera camera = Camera::LookAt({0.0f, 2.0f, -4.0f}, {0.0f, 0.4f, 0.0f}, {0.0f, 1.0f, 0.0f});
        RenderScene scene;
        scene.camera = RenderCamera{.camera = camera,
                                    .previous_camera = camera,
                                    .aperture = TEST_APERTURE,
                                    .shutter_speed = TEST_SHUTTER_SPEED,
                                    .iso = TEST_ISO,
                                    .anti_aliasing = AntiAliasingMode::None};
        scene.uniform_environment = Float3{1.0f, 1.0f, 1.0f};
        scene.lights.push_back(
            {.type = RenderLightType::Directional, .to_light = {0.3f, 0.8f, -0.5f}, .intensity = 1.0f});
        // 0: トゥーン、1: 滑らかな Lit（smoothness 1。床と箱）。
        scene.materials.push_back({.model = DeferredFixture::BUILTIN_MODEL, .material = toon_index, .mtoon = true});
        scene.materials.push_back(
            {.asset = {.guid = *Guid::Parse("6a0000000000000000000000000000e3"), .file_id = 2100000}});
        scene.meshes.push_back(MakeItem({10.0f, 0.1f, 10.0f}, {0.0f, -0.05f, 0.0f}, DeferredFixture::CUBE_MESH, 1));
        scene.meshes.push_back(MakeItem({1.0f, 1.0f, 1.0f}, {0.0f, 0.5f, 0.0f}, DeferredFixture::SPHERE_MESH, 0));
        scene.meshes.push_back(MakeItem({1.0f, 1.0f, 1.0f}, {1.0f, 0.5f, 0.0f}, DeferredFixture::CUBE_MESH, 1));
        return scene;
    }

    struct ToonPixels
    {
        std::vector<std::pair<uint32_t, uint32_t>> pixels;
        Tests::DeferredFrame frame;
    };

    // FRAMES 回描き、最後のフレームと、ステンシルに印のある（トゥーンの）画素を返す。
    ToonPixels RenderToon(bool receive)
    {
        const ScreenSpaceVolume volume;
        DeferredFixture fixture(TARGET_SIZE, TARGET_SIZE);
        fixture.volume_stack = &volume.stack;
        fixture.SetToonScreenSpaceReceive(receive, receive);
        const uint32_t toon_index = fixture.AddToonMaterial(MToonMaterialGpu{});
        const RenderScene scene = MakeScene(toon_index);
        ToonPixels result;
        for (uint32_t index = 0; index < FRAMES; ++index)
        {
            if (index + 1 == FRAMES)
            {
                fixture.ReadBackStencilPlane();
            }
            result.frame = fixture.Render(scene);
        }
        // ステンシルの面全体から、印のある画素をすべて拾う。
        REQUIRE(result.frame.stencil_plane.size() == static_cast<size_t>(TARGET_SIZE) * TARGET_SIZE);
        for (uint32_t y = 0; y < TARGET_SIZE; ++y)
        {
            for (uint32_t x = 0; x < TARGET_SIZE; ++x)
            {
                if (result.frame.stencil_plane[static_cast<size_t>(y) * TARGET_SIZE + x] != 0)
                {
                    result.pixels.emplace_back(x, y);
                }
            }
        }
        CHECK(fixture.GetDebugMessageCount() == 0);
        return result;
    }

    // トゥーンに掛けない設定で FRAMES 回描き、最後のフレームを返す。
    Tests::DeferredFrame RenderLastFrame(bool reflection)
    {
        const ScreenSpaceVolume volume(reflection);
        DeferredFixture fixture(TARGET_SIZE, TARGET_SIZE);
        fixture.volume_stack = &volume.stack;
        const RenderScene scene = MakeScene(fixture.AddToonMaterial(MToonMaterialGpu{}));
        Tests::DeferredFrame frame;
        for (uint32_t index = 0; index < FRAMES; ++index)
        {
            frame = fixture.Render(scene);
        }
        CHECK(fixture.GetDebugMessageCount() == 0);
        return frame;
    }
}

TEST_CASE("ScreenSpace: SSR は滑らかな床に映り、SSR が無いときと Scene Color が変わる")
{
    const Tests::DeferredFrame with_ssr = RenderLastFrame(true);
    const Tests::DeferredFrame without_ssr = RenderLastFrame(false);
    const Tests::FloatImage& ssr = with_ssr.screen_space_reflection;
    REQUIRE_FALSE(ssr.values.empty());
    CHECK(without_ssr.screen_space_reflection.values.empty());
    REQUIRE(with_ssr.scene_color.values.size() == without_ssr.scene_color.values.size());
    uint32_t hits = 0;
    uint32_t changed = 0;
    for (uint32_t y = 0; y < TARGET_SIZE; ++y)
    {
        for (uint32_t x = 0; x < TARGET_SIZE; ++x)
        {
            if (ssr.At(x, y, 3) <= 0.0f)
            {
                continue;
            }
            ++hits;
            for (uint32_t channel = 0; channel < 3; ++channel)
            {
                if (with_ssr.scene_color.At(x, y, channel) != without_ssr.scene_color.At(x, y, channel))
                {
                    ++changed;
                    break;
                }
            }
        }
    }
    CHECK(hits > 0);
    CHECK(changed > 0);
}

TEST_CASE("ScreenSpace: GTAO は物陰で 1 未満、空で 1")
{
    const Tests::DeferredFrame frame = RenderLastFrame(false);
    const Tests::FloatImage& ao = frame.ambient_occlusion;
    REQUIRE_FALSE(ao.values.empty());
    // カメラは 22 度ほど見下ろし、床の奥の端より上の画面の最上段は空になる。
    for (uint32_t x = 0; x < TARGET_SIZE; ++x)
    {
        CAPTURE(x);
        CHECK(ao.At(x, 0, 0) == 1.0f);
    }
    // 箱と床、箱と球が接するところに、遮蔽のはっきりした画素がある。
    float lowest = 1.0f;
    for (const float value : ao.values)
    {
        lowest = value < lowest ? value : lowest;
    }
    CHECK(lowest < 0.9f);
}

TEST_CASE("ScreenSpace: Ambient Occlusion のデバッグ表示は、SSAO があると GBuffer の AO に GTAO を掛ける")
{
    // SSAO の有無で、Ambient Occlusion のデバッグ表示を比べる（SSAO が無ければ GBuffer1 の A だけ）。
    const auto render_debug_view = [](const VolumeStack* stack) {
        DeferredFixture fixture(TARGET_SIZE, TARGET_SIZE);
        fixture.volume_stack = stack;
        const RenderScene scene = MakeScene(fixture.AddToonMaterial(MToonMaterialGpu{}));
        Tests::DeferredFrame frame = fixture.Render(scene, DrawMode::Shaded, DebugViewMode::AmbientOcclusion);
        CHECK(fixture.GetDebugMessageCount() == 0);
        return frame;
    };
    const ScreenSpaceVolume volume(false);
    const Tests::DeferredFrame with_gtao = render_debug_view(&volume.stack);
    const Tests::DeferredFrame without_gtao = render_debug_view(nullptr);
    REQUIRE_FALSE(with_gtao.debug_view.values.empty());
    REQUIRE(with_gtao.debug_view.values.size() == without_gtao.debug_view.values.size());
    // 半精度の描画先なので、丸めの分だけ許す。
    constexpr float HALF_TOLERANCE = 1.0f / 1024.0f;
    bool darker = false;
    for (uint32_t y = 0; y < TARGET_SIZE; ++y)
    {
        for (uint32_t x = 0; x < TARGET_SIZE; ++x)
        {
            const float with_value = with_gtao.debug_view.At(x, y, 0);
            const float without_value = without_gtao.debug_view.At(x, y, 0);
            CAPTURE(x);
            CAPTURE(y);
            CHECK(with_value <= without_value + HALF_TOLERANCE);
            darker = darker || with_value < without_value - 0.05f;
        }
    }
    CHECK(darker);
}

TEST_CASE("ToonScreenSpace: アセットの設定が false なら、トゥーンの画素に SSAO と SSR を掛けない")
{
    const ToonPixels result = RenderToon(false);
    REQUIRE_FALSE(result.pixels.empty());
    const Tests::FloatImage& ao = result.frame.ambient_occlusion;
    const Tests::FloatImage& ssr = result.frame.screen_space_reflection;
    REQUIRE_FALSE(ao.values.empty());
    REQUIRE_FALSE(ssr.values.empty());
    for (const auto& [x, y] : result.pixels)
    {
        CAPTURE(x);
        CAPTURE(y);
        CHECK(ao.At(x, y, 0) == 1.0f);
        for (uint32_t channel = 0; channel < 4; ++channel)
        {
            CHECK(ssr.At(x, y, channel) == 0.0f);
        }
    }
}

TEST_CASE("ToonScreenSpace: アセットの設定が true なら、トゥーンの画素に SSAO と SSR を掛ける")
{
    const ToonPixels result = RenderToon(true);
    REQUIRE_FALSE(result.pixels.empty());
    const Tests::FloatImage& ao = result.frame.ambient_occlusion;
    const Tests::FloatImage& ssr = result.frame.screen_space_reflection;
    REQUIRE_FALSE(ao.values.empty());
    REQUIRE_FALSE(ssr.values.empty());
    bool occluded = false;
    bool reflected = false;
    for (const auto& [x, y] : result.pixels)
    {
        occluded = occluded || ao.At(x, y, 0) < 1.0f;
        reflected = reflected || ssr.At(x, y, 3) > 0.0f;
    }
    CHECK(occluded);
    CHECK(reflected);
}

TEST_CASE("RendererFeatures: enabled が false の Renderer Feature はパスを足さない（D-EDT-41）")
{
    const ScreenSpaceVolume volume;
    DeferredFixture fixture(TARGET_SIZE, TARGET_SIZE);
    fixture.volume_stack = &volume.stack;
    const RenderScene scene = MakeScene(fixture.AddToonMaterial(MToonMaterialGpu{}));
    const auto ran = [&fixture](std::string_view name) {
        const std::vector<std::string>& names = fixture.GetExecutedPassNames();
        return std::ranges::find(names, name) != names.end();
    };

    // 一覧に無い Feature は、いままでどおり足す。
    (void)fixture.Render(scene);
    CHECK(ran("ToonForward"));

    const std::array disabled{
        Asset::RendererFeatureDesc{.name = std::string(ToonRenderFeature::NAME), .enabled = false}};
    fixture.SetRendererFeatures(disabled);
    (void)fixture.Render(scene);
    CHECK_FALSE(ran("ToonForward"));

    const std::array enabled{Asset::RendererFeatureDesc{.name = std::string(ToonRenderFeature::NAME), .enabled = true}};
    fixture.SetRendererFeatures(enabled);
    (void)fixture.Render(scene);
    CHECK(ran("ToonForward"));
    CHECK(fixture.GetDebugMessageCount() == 0);
}
