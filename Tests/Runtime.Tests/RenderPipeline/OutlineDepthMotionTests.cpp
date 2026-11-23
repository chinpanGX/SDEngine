#include <cmath>
#include <cstdint>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/Vrm/MToonMaterialDesc.h"
#include "Core/Math.h"
#include "RenderPipeline/Camera.h"
#include "RenderPipeline/RenderScene.h"
#include "RenderPipeline/Toon/MToonMaterialGpu.h"

#include "DeferredTestFixture.h"

// Toon のアウトライン（FR-TOON-04）の GPU の確認。アウトラインの画素で Depth が書かれ、Scene Color が変わり、
// Motion Vectors が書かれ、Debug Layer が静かなこと。アウトラインの HLSL は、ここで初めて実行時にコンパイルされる。

namespace
{
    using namespace SDEngine;
    using SDEngine::Tests::DeferredFixture;

    constexpr uint32_t TARGET_SIZE = 64;
    constexpr uint32_t ROW = TARGET_SIZE / 2;
    constexpr float MOVE_X = 0.2f;

    struct RowResult
    {
        std::vector<float> depth;
        Tests::DeferredFrame frame;
    };

    // 中央の Toon の球を 1 つ描き、中央の行の左半分（x = 0..31）の深度を読む。
    RowResult RenderRow(Asset::OutlineWidthMode mode, float move_x = 0.0f)
    {
        DeferredFixture fixture(TARGET_SIZE, TARGET_SIZE);
        RenderPipeline::MToonMaterialGpu toon;
        toon.outline_width_mode = mode;
        toon.outline_width_factor = 0.3f;
        toon.outline_color = {1.0f, 0.0f, 0.0f};
        toon.outline_lighting_mix = 0.0f;
        const uint32_t toon_index = fixture.AddToonMaterial(toon);
        for (uint32_t x = 0; x < TARGET_SIZE / 2; ++x)
        {
            fixture.ProbeDepth(x, ROW);
        }

        RenderPipeline::RenderScene scene;
        scene.camera =
            RenderPipeline::RenderCamera{.camera = RenderPipeline::Camera::LookAt({0, 0, -8}, {0, 0, 0}, {0, 1, 0})};
        scene.materials.push_back({.model = DeferredFixture::BUILTIN_MODEL, .material = toon_index, .mtoon = true});
        RenderPipeline::RenderMeshItem item;
        item.world = Multiply(MakeScaling({2.0f, 2.0f, 2.0f}), MakeTranslation({0.0f, 0.0f, 0.0f}));
        // 前のフレームは move_x だけ左にいた（今のフレームで +x に動いた）。
        item.previous_world = Multiply(MakeScaling({2.0f, 2.0f, 2.0f}), MakeTranslation({-move_x, 0.0f, 0.0f}));
        item.model = DeferredFixture::BUILTIN_MODEL;
        item.mesh = DeferredFixture::SPHERE_MESH;
        item.material_first = 0;
        item.material_count = 1;
        scene.meshes.push_back(item);

        RowResult result;
        result.frame = fixture.Render(scene);
        CHECK(fixture.GetDebugMessageCount() == 0);
        result.depth = result.frame.depth;
        return result;
    }

    void CheckOutlineWritesDepth(Asset::OutlineWidthMode mode)
    {
        const RowResult none = RenderRow(Asset::OutlineWidthMode::None, MOVE_X);
        const RowResult outlined = RenderRow(mode, MOVE_X);
        REQUIRE(none.depth.size() == TARGET_SIZE / 2);
        REQUIRE(outlined.depth.size() == TARGET_SIZE / 2);
        // 球の本体の中央の画素の Motion Vectors（UV）。アウトラインの画素も、同じだけ動いたことを確かめる基準にする。
        const float body_u = none.frame.motion_vectors.At(TARGET_SIZE / 2, ROW, 0);
        REQUIRE(body_u > 0.0f);
        uint32_t changed = 0;
        for (uint32_t x = 0; x < TARGET_SIZE / 2; ++x)
        {
            if (outlined.depth[x] != none.depth[x])
            {
                ++changed;
                // アウトラインの画素は Scene Color が変わり、Motion Vectors が球の動きと同じ向きと量で書かれる（D-RND-10）。
                CHECK(outlined.frame.scene_color.At(x, ROW, 0) != none.frame.scene_color.At(x, ROW, 0));
                // Approx の許容は scale(1.0) を含み、body_u（約 0.02）では緩すぎるため、本体の動きとの比で直接比べる。
                const float u = outlined.frame.motion_vectors.At(x, ROW, 0);
                CHECK(u > body_u * 0.75f);
                CHECK(u < body_u * 1.25f);
                CHECK(std::fabs(outlined.frame.motion_vectors.At(x, ROW, 1)) < body_u * 0.25f);
            }
        }
        CHECK(changed > 0);
    }
}

TEST_CASE("world coordinates outline writes depth and color on the silhouette") // FR-TOON-04
{
    CheckOutlineWritesDepth(Asset::OutlineWidthMode::WorldCoordinates);
}

TEST_CASE("screen coordinates outline writes depth and color on the silhouette") // FR-TOON-04
{
    CheckOutlineWritesDepth(Asset::OutlineWidthMode::ScreenCoordinates);
}
