#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include "Core/Guid.h"
#include "Core/Math.h"
#include "RenderPipeline/Camera.h"
#include "RenderPipeline/RenderScene.h"
#include "RenderPipeline/Volume/Overrides/AerialPerspective.h"
#include "RenderPipeline/Volume/VolumeProfile.h"

#include "DeferredTestFixture.h"

// Render Pipeline Asset の Default Profile が、DeferredRenderer の Volume のブレンドに届くこと（D-PH-63）。
// 届いたかは、Default Profile だけが Aerial Perspective を Enabled にしたときに、空気遠近のパスが入るかで見る。
namespace
{
    using namespace SDEngine;
    using namespace SDEngine::RenderPipeline;

    TEST_CASE("default volume profile from the provider reaches the renderer's volume blend")
    {
        VolumeProfile profile;
        AerialPerspective& aerial = profile.Add<AerialPerspective>();
        aerial.enabled.override_state = true;
        aerial.enabled.value = true;
        const VolumeProfile* current = &profile;

        // provider が指す Profile より先に renderer を壊す（宣言をあとにする）。
        Tests::DeferredFixture fixture(64, 64);
        const auto material = Guid::Parse("6a0000000000000000000000000000e1");
        REQUIRE(material.has_value());

        // Volume が無く、一様な環境でないシーン。
        RenderScene scene;
        scene.camera =
            RenderCamera{.camera = Camera::LookAt({0.0f, 0.0f, -8.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f})};
        scene.materials.push_back({.asset = {.guid = *material, .file_id = 2100000}});
        RenderMeshItem item;
        item.world = MakeScaling({2.0f, 2.0f, 2.0f});
        item.previous_world = item.world;
        item.model = Tests::DeferredFixture::BUILTIN_MODEL;
        item.mesh = Tests::DeferredFixture::CUBE_MESH;
        item.material_first = 0;
        item.material_count = 1;
        scene.meshes.push_back(item);

        const auto ran = [&fixture](std::string_view name) {
            const std::vector<std::string>& names = fixture.GetExecutedPassNames();
            return std::ranges::find(names, name) != names.end();
        };

        // Default Profile が届けば、Volume が無くても空気遠近のパスが入る。
        fixture.SetDefaultVolumeProfileProvider([&current] { return current; });
        (void)fixture.Render(scene);
        CHECK(ran("AerialPerspectiveLut"));
        CHECK(fixture.GetDebugMessageCount() == 0);

        // provider が nullptr を返すと、Default Profile 無しになり、パスは入らない。
        current = nullptr;
        (void)fixture.Render(scene);
        CHECK_FALSE(ran("AerialPerspectiveLut"));
    }
}
