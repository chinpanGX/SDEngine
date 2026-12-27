#include <cmath>
#include <cstdint>
#include <vector>

#include <doctest/doctest.h>

#include "Common/TestGuid.h"
#include "RenderPipeline/UI/UiDrawList.h"
#include "Runtime/RenderExtractSystem.h"
#include "Runtime/UiExtractSystem.h"
#include "Scene/EntityInfo.h"
#include "Scene/Hierarchy.h"
#include "Scene/Scene.h"
#include "Scene/Transform.h"
#include "Scene/UI/Canvas.h"
#include "Scene/UI/CanvasScaler.h"
#include "Scene/UI/Image.h"
#include "Scene/UI/RectTransform.h"
#include "Scene/UI/UiLayoutSystem.h"

namespace
{
    using SDEngine::Float2;
    using SDEngine::RenderPipeline::UiImageItem;
    using SDEngine::Scene::Canvas;
    using SDEngine::Scene::CanvasScaler;
    using SDEngine::Scene::Entity;
    using SDEngine::Scene::EntityInfo;
    using SDEngine::Scene::Image;
    using SDEngine::Scene::RectTransform;

    constexpr float PIXEL_TOLERANCE = 0.01f;

    struct UiExtractFixture
    {
        SDEngine::Scene::Scene scene;
        SDEngine::Scene::UiLayoutSystem layout;
        SDEngine::UiExtractSystem extract;
        uint32_t next_id = 1;

        UiExtractFixture()
        {
            this->scene.SetUiScreenSize({1920, 1080});
        }

        Entity Make(const Entity* parent = nullptr)
        {
            Entity entity = *this->scene.CreateEntity(SDEngine::Tests::TestGuid(this->next_id++));
            entity.Add(EntityInfo{});
            entity.Add(SDEngine::Scene::Transform{});
            if (parent != nullptr)
            {
                const uint32_t index =
                    parent->Has<SDEngine::Scene::Children>()
                        ? static_cast<uint32_t>(parent->Read<SDEngine::Scene::Children>().children.size())
                        : 0;
                REQUIRE(this->scene.SetParent(entity, *parent, index).has_value());
            }
            return entity;
        }

        Entity MakeCanvas(int32_t sorting_order)
        {
            Entity entity = this->Make();
            entity.Add(Canvas{.sorting_order = sorting_order});
            return entity;
        }

        // アンカーは親の左下、pivot は中央。
        Entity MakeImage(const Entity& parent, Float2 position, Float2 size, float red)
        {
            Entity entity = this->Make(&parent);
            entity.Add(RectTransform{.anchor_min = {0.0f, 0.0f},
                                     .anchor_max = {0.0f, 0.0f},
                                     .anchored_position = {position.x, position.y},
                                     .size_delta = {size.x, size.y}});
            entity.Add(Image{.color = {red, 0.0f, 0.0f, 1.0f}});
            return entity;
        }

        const std::vector<UiImageItem>& Update()
        {
            this->layout.Update(this->scene);
            SDEngine::Scene::SystemContext context{this->scene, {}};
            this->extract.Update(context);
            return SDEngine::GetRenderExtractContext().ui.images;
        }
    };

    void CheckFloat2(const Float2& actual, const Float2& expected)
    {
        CHECK(std::abs(actual.x - expected.x) <= PIXEL_TOLERANCE);
        CHECK(std::abs(actual.y - expected.y) <= PIXEL_TOLERANCE);
    }
}

TEST_CASE("ui extract: items follow the draw order")
{
    UiExtractFixture fixture;
    // 先に作った Canvas を手前にする（追加の順に並べる実装を落とす）。
    const Entity front = fixture.MakeCanvas(1);
    const Entity back = fixture.MakeCanvas(0);
    CanvasScaler scaler;
    scaler.ui_scale_mode = SDEngine::Scene::CanvasScaleMode::ScaleWithScreenSize;
    scaler.reference_resolution = {960.0f, 540.0f};
    back.Add(scaler);
    fixture.MakeImage(front, {300.0f, 200.0f}, {60.0f, 30.0f}, 0.25f);
    fixture.MakeImage(back, {100.0f, 50.0f}, {40.0f, 20.0f}, 0.5f);

    const std::vector<UiImageItem>& images = fixture.Update();
    REQUIRE(images.size() == 2);

    // 奥の Canvas は倍率 2。画面の高さ 1080 から、Y を下向きにする。
    CHECK(images[0].color.x == 0.5f);
    CheckFloat2(images[0].rect_min, {-20.0f, -10.0f});
    CheckFloat2(images[0].rect_size, {40.0f, 20.0f});
    CheckFloat2(images[0].to_pixel.x_axis, {2.0f, 0.0f});
    CheckFloat2(images[0].to_pixel.y_axis, {0.0f, -2.0f});
    CheckFloat2(images[0].to_pixel.origin, {200.0f, 980.0f});

    CHECK(images[1].color.x == 0.25f);
    CheckFloat2(images[1].rect_min, {-30.0f, -15.0f});
    CheckFloat2(images[1].to_pixel.x_axis, {1.0f, 0.0f});
    CheckFloat2(images[1].to_pixel.y_axis, {0.0f, -1.0f});
    CheckFloat2(images[1].to_pixel.origin, {300.0f, 880.0f});
}

TEST_CASE("ui extract: hidden, disabled and deleted images are left out")
{
    UiExtractFixture fixture;
    const Entity canvas = fixture.MakeCanvas(0);
    Entity hidden_parent = fixture.Make(&canvas);
    hidden_parent.Add(RectTransform{});
    fixture.MakeImage(hidden_parent, {10.0f, 10.0f}, {10.0f, 10.0f}, 0.1f);
    Entity disabled = fixture.MakeImage(canvas, {20.0f, 20.0f}, {10.0f, 10.0f}, 0.2f);
    const Entity deleted = fixture.MakeImage(canvas, {30.0f, 30.0f}, {10.0f, 10.0f}, 0.3f);
    REQUIRE(fixture.Update().size() == 3);

    hidden_parent.Get<EntityInfo>().is_active = false;
    disabled.Get<Image>().enabled = false;
    fixture.scene.DestroyEntity(deleted);
    CHECK(fixture.Update().empty());

    fixture.MakeImage(canvas, {40.0f, 40.0f}, {10.0f, 10.0f}, 0.4f);
    const std::vector<UiImageItem>& images = fixture.Update();
    REQUIRE(images.size() == 1);
    CHECK(images[0].color.x == 0.4f);
}
