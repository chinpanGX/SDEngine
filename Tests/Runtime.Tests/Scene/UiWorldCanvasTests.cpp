#include <array>
#include <cmath>
#include <optional>
#include <string>

#include <doctest/doctest.h>

#include "Common/AllocationCounter.h"
#include "Common/TestGuid.h"
#include "Scene/EntityInfo.h"
#include "Scene/Hierarchy.h"
#include "Scene/Scene.h"
#include "Scene/SceneLoader.h"
#include "Scene/SceneWriter.h"
#include "Scene/Transform.h"
#include "Scene/TransformSystem.h"
#include "Scene/UI/Canvas.h"
#include "Scene/UI/CanvasScaler.h"
#include "Scene/UI/Image.h"
#include "Scene/UI/RectTransform.h"
#include "Scene/UI/UiHitTest.h"
#include "Scene/UI/UiLayoutResult.h"
#include "Scene/UI/UiLayoutSystem.h"
#include "Scene/UI/UiWorldCanvas.h"

// World Space の Canvas の配置。期待値は、Transform の式を手で計算した値。
namespace
{
    using SDEngine::Quaternion;
    using SDEngine::Vector2;
    using SDEngine::Vector3;
    using SDEngine::Scene::Canvas;
    using SDEngine::Scene::CanvasRenderMode;
    using SDEngine::Scene::ComputeUiWorldCorners;
    using SDEngine::Scene::Entity;
    using SDEngine::Scene::EntityInfo;
    using SDEngine::Scene::RectTransform;
    using SDEngine::Scene::Transform;
    using SDEngine::Scene::UiLayoutResult;
    using SDEngine::Scene::UiScreenSize;
    using SDEngine::Scene::UiWorldCanvas;
    using SDEngine::Tests::TestGuid;

    constexpr double TOLERANCE = 0.001;
    const Quaternion QUARTER_TURN_X{0.70710678f, 0.0f, 0.0f, 0.70710678f};
    const Quaternion QUARTER_TURN_Y{0.0f, 0.70710678f, 0.0f, 0.70710678f};
    const Quaternion QUARTER_TURN_Z{0.0f, 0.0f, 0.70710678f, 0.70710678f};

    struct WorldUiFixture
    {
        SDEngine::Scene::Scene scene;
        SDEngine::Scene::UiLayoutSystem system;
        uint32_t next_id = 1;

        WorldUiFixture()
        {
            this->scene.SetUiScreenSize(UiScreenSize{800, 600});
        }

        Entity Make(std::optional<Entity> parent, std::optional<Transform> transform)
        {
            Entity entity = *this->scene.CreateEntity(TestGuid(this->next_id++));
            entity.Add(EntityInfo{});
            if (transform)
            {
                entity.Add(*transform);
            }
            if (parent)
            {
                const uint32_t index =
                    parent->Has<SDEngine::Scene::Children>()
                        ? static_cast<uint32_t>(parent->Read<SDEngine::Scene::Children>().children.size())
                        : 0;
                REQUIRE(this->scene.SetParent(entity, *parent, index).has_value());
            }
            return entity;
        }

        Entity MakeCanvas(const Canvas& canvas, const RectTransform& rect, std::optional<Transform> transform,
                          std::optional<Entity> parent = std::nullopt)
        {
            Entity entity = this->Make(parent, transform);
            entity.Add(rect);
            entity.Add(canvas);
            return entity;
        }

        // 400 x 200、pivot は中央、位置 (1, 2, 5)、Y に 90 度、拡大 0.01。
        // Canvas の右（+X）はワールドの -Z、Canvas の奥（+Z）はワールドの +X を向く。
        Entity MakeTurnedCanvas()
        {
            return this->MakeCanvas(Canvas{.render_mode = CanvasRenderMode::WorldSpace},
                                    RectTransform{.size_delta = {400.0f, 200.0f}},
                                    Transform{.local_position = {1.0f, 2.0f, 5.0f},
                                              .local_rotation = QUARTER_TURN_Y,
                                              .local_scale = {0.01f, 0.01f, 0.01f}});
        }

        Entity MakeRect(Entity parent, const RectTransform& rect, const Transform& transform = {})
        {
            Entity entity = this->Make(parent, transform);
            entity.Add(rect);
            return entity;
        }

        void Update()
        {
            SDEngine::Scene::UpdateTransforms(this->scene);
            this->system.Update(this->scene);
        }
    };

    void CheckPoint(const Vector3& actual, const Vector3& expected)
    {
        CAPTURE(actual.x);
        CAPTURE(actual.y);
        CAPTURE(actual.z);
        CHECK(std::abs(actual.x - expected.x) <= TOLERANCE);
        CHECK(std::abs(actual.y - expected.y) <= TOLERANCE);
        CHECK(std::abs(actual.z - expected.z) <= TOLERANCE);
    }

    // element の四隅。左下、左上、右上、右下の順。
    std::array<Vector3, 4> Corners(Entity canvas, Entity element)
    {
        REQUIRE(canvas.Has<UiWorldCanvas>());
        REQUIRE(element.Has<UiLayoutResult>());
        return ComputeUiWorldCorners(element.Read<UiLayoutResult>(), canvas.Read<UiWorldCanvas>().canvas_to_world);
    }

    void CheckCorners(Entity canvas, Entity element, const std::array<Vector3, 4>& expected)
    {
        const std::array<Vector3, 4> corners = Corners(canvas, element);
        for (size_t index = 0; index < corners.size(); ++index)
        {
            CAPTURE(index);
            CheckPoint(corners[index], expected[index]);
        }
    }

    const std::array<Vector3, 4> TURNED_CORNERS{Vector3{1.0f, 1.0f, 7.0f}, Vector3{1.0f, 3.0f, 7.0f},
                                                Vector3{1.0f, 3.0f, 3.0f}, Vector3{1.0f, 1.0f, 3.0f}};
}

TEST_CASE("ui world: corners follow position rotation and scale")
{
    WorldUiFixture fixture;
    const Entity canvas = fixture.MakeTurnedCanvas();
    fixture.Update();

    CheckCorners(canvas, canvas, TURNED_CORNERS);
    CheckPoint(canvas.Read<UiWorldCanvas>().center, {1.0f, 2.0f, 5.0f});
    CHECK(canvas.Read<UiWorldCanvas>().size == Vector2{400.0f, 200.0f});
}

TEST_CASE("ui world: corners use the pivot")
{
    WorldUiFixture fixture;
    const Entity canvas = fixture.MakeCanvas(Canvas{.render_mode = CanvasRenderMode::WorldSpace},
                                             RectTransform{.size_delta = {400.0f, 200.0f}, .pivot = {0.0f, 0.0f}},
                                             Transform{.local_position = {1.0f, 2.0f, 5.0f},
                                                       .local_rotation = QUARTER_TURN_Z,
                                                       .local_scale = {0.01f, 0.02f, 1.0f}});
    fixture.Update();

    CheckCorners(
        canvas, canvas,
        {Vector3{1.0f, 2.0f, 5.0f}, Vector3{-3.0f, 2.0f, 5.0f}, Vector3{-3.0f, 6.0f, 5.0f}, Vector3{1.0f, 6.0f, 5.0f}});
    CheckPoint(canvas.Read<UiWorldCanvas>().center, {-1.0f, 4.0f, 5.0f});
}

TEST_CASE("ui world: corners use the parent transform")
{
    WorldUiFixture fixture;
    const Entity parent =
        fixture.Make(std::nullopt, Transform{.local_position = {10.0f, 0.0f, 0.0f}, .local_scale = {2.0f, 2.0f, 2.0f}});
    const Entity canvas = fixture.MakeCanvas(
        Canvas{.render_mode = CanvasRenderMode::WorldSpace}, RectTransform{.size_delta = {400.0f, 200.0f}},
        Transform{.local_position = {1.0f, 0.0f, 0.0f}, .local_scale = {0.01f, 0.01f, 0.01f}}, parent);
    fixture.Update();

    CheckCorners(canvas, canvas,
                 {Vector3{8.0f, -2.0f, 0.0f}, Vector3{8.0f, 2.0f, 0.0f}, Vector3{16.0f, 2.0f, 0.0f},
                  Vector3{16.0f, -2.0f, 0.0f}});
}

TEST_CASE("ui world: canvas without transform uses identity")
{
    WorldUiFixture fixture;
    const Entity parent = fixture.Make(std::nullopt, Transform{.local_position = {10.0f, 0.0f, 0.0f}});
    const Entity canvas = fixture.MakeCanvas(Canvas{.render_mode = CanvasRenderMode::WorldSpace},
                                             RectTransform{.size_delta = {400.0f, 200.0f}}, std::nullopt, parent);
    fixture.Update();

    REQUIRE(canvas.Has<UiWorldCanvas>());
    CheckCorners(canvas, canvas,
                 {Vector3{-200.0f, -100.0f, 0.0f}, Vector3{-200.0f, 100.0f, 0.0f}, Vector3{200.0f, 100.0f, 0.0f},
                  Vector3{200.0f, -100.0f, 0.0f}});
    CheckPoint(canvas.Read<UiWorldCanvas>().center, {0.0f, 0.0f, 0.0f});
}

TEST_CASE("ui world: child corners")
{
    WorldUiFixture fixture;
    const Entity canvas = fixture.MakeTurnedCanvas();
    const Entity child =
        fixture.MakeRect(canvas, RectTransform{.anchored_position = {50.0f, 25.0f}, .size_delta = {100.0f, 50.0f}});
    fixture.Update();

    CheckCorners(
        canvas, child,
        {Vector3{1.0f, 2.0f, 5.0f}, Vector3{1.0f, 2.5f, 5.0f}, Vector3{1.0f, 2.5f, 4.0f}, Vector3{1.0f, 2.0f, 4.0f}});
}

TEST_CASE("ui world: tilted child keeps its depth")
{
    WorldUiFixture fixture;
    const Entity canvas = fixture.MakeTurnedCanvas();
    const Entity child = fixture.MakeRect(canvas, RectTransform{.size_delta = {100.0f, 50.0f}},
                                          Transform{.local_rotation = QUARTER_TURN_X});
    fixture.Update();

    const std::array<Vector3, 4> corners = Corners(canvas, child);
    CheckPoint(corners[0], {0.75f, 2.0f, 5.5f});
    CheckPoint(corners[1], {1.25f, 2.0f, 5.5f});
}

TEST_CASE("ui world: screen size and scaler are ignored")
{
    WorldUiFixture fixture;
    const Entity canvas = fixture.MakeTurnedCanvas();
    canvas.Add(SDEngine::Scene::CanvasScaler{.ui_scale_mode = SDEngine::Scene::CanvasScaleMode::ScaleWithScreenSize});
    const Entity child = fixture.MakeRect(canvas, RectTransform{});

    for (const UiScreenSize screen : {UiScreenSize{1920, 1080}, UiScreenSize{640, 360}})
    {
        CAPTURE(screen.width);
        fixture.scene.SetUiScreenSize(screen);
        fixture.Update();
        CHECK(canvas.Read<UiLayoutResult>().scale_factor == 1.0f);
        CHECK(child.Read<UiLayoutResult>().scale_factor == 1.0f);
        CheckCorners(canvas, canvas, TURNED_CORNERS);
    }
}

TEST_CASE("ui world: missing field reads as overlay")
{
    SDEngine::Scene::Scene scene;
    const SDEngine::Guid guid = TestGuid(1);
    Entity entity = *scene.CreateEntity(guid);
    entity.Add(EntityInfo{.name = "ui"});
    entity.Add(Transform{});
    entity.Add(RectTransform{.size_delta = {400.0f, 200.0f}});
    entity.Add(Canvas{.render_mode = CanvasRenderMode::WorldSpace});

    auto text = SDEngine::Scene::WriteSceneYaml(scene);
    REQUIRE(text.has_value());
    // 項目の行を消して、項目ができる前のシーンと同じ形にする。
    const size_t begin = text->find("m_RenderMode:");
    REQUIRE(begin != std::string::npos);
    const size_t line_begin = text->rfind('\n', begin) + 1;
    const size_t line_end = text->find('\n', begin);
    REQUIRE(line_end != std::string::npos);
    text->erase(line_begin, line_end + 1 - line_begin);

    SDEngine::Scene::Scene loaded;
    const auto result = SDEngine::Scene::LoadSceneYaml(loaded, *text);
    INFO((result.has_value() ? std::string() : result.error().message));
    REQUIRE(result.has_value());
    const auto loaded_entity = loaded.FindEntity(guid);
    REQUIRE(loaded_entity.has_value());
    CHECK(loaded_entity->Read<Canvas>().render_mode == CanvasRenderMode::ScreenSpaceOverlay);

    loaded.SetUiScreenSize(UiScreenSize{800, 600});
    SDEngine::Scene::UiLayoutSystem system;
    SDEngine::Scene::UpdateTransforms(loaded);
    system.Update(loaded);
    CHECK_FALSE(loaded_entity->Has<UiWorldCanvas>());
    CHECK(loaded_entity->Read<UiLayoutResult>().rect.size == Vector2{800.0f, 600.0f});
}

TEST_CASE("ui world: render mode round trip")
{
    SDEngine::Scene::Scene scene;
    const SDEngine::Guid guid = TestGuid(1);
    Entity entity = *scene.CreateEntity(guid);
    entity.Add(EntityInfo{.name = "ui"});
    entity.Add(Canvas{.render_mode = CanvasRenderMode::WorldSpace});

    const auto text = SDEngine::Scene::WriteSceneYaml(scene);
    REQUIRE(text.has_value());
    CAPTURE(*text);
    // 値は Unity と同じ 2。
    CHECK(text->find("m_RenderMode: 2") != std::string::npos);
    SDEngine::Scene::Scene loaded;
    REQUIRE(SDEngine::Scene::LoadSceneYaml(loaded, *text).has_value());
    CHECK(loaded.FindEntity(guid)->Read<Canvas>().render_mode == CanvasRenderMode::WorldSpace);
}

TEST_CASE("ui world: switching back removes the result")
{
    WorldUiFixture fixture;
    const Entity canvas = fixture.MakeTurnedCanvas();
    fixture.Update();
    REQUIRE(canvas.Has<UiWorldCanvas>());

    canvas.Get<Canvas>().render_mode = CanvasRenderMode::ScreenSpaceOverlay;
    fixture.Update();
    CHECK_FALSE(canvas.Has<UiWorldCanvas>());
    CHECK(canvas.Read<UiLayoutResult>().rect.size == Vector2{800.0f, 600.0f});
}

TEST_CASE("ui world: removing the canvas removes the result")
{
    WorldUiFixture fixture;
    const Entity canvas = fixture.MakeTurnedCanvas();
    const Entity moved = fixture.MakeTurnedCanvas();
    const Entity overlay = fixture.MakeCanvas(Canvas{}, RectTransform{}, Transform{});
    fixture.Update();
    REQUIRE(canvas.Has<UiWorldCanvas>());
    REQUIRE(moved.Has<UiWorldCanvas>());

    canvas.Remove<Canvas>();
    REQUIRE(fixture.scene.SetParent(moved, overlay, 0).has_value());
    fixture.Update();
    CHECK_FALSE(canvas.Has<UiWorldCanvas>());
    // ほかの Canvas の子になった Canvas は、根ではない。
    CHECK_FALSE(moved.Has<UiWorldCanvas>());
}

TEST_CASE("ui world: nested canvas follows the root")
{
    WorldUiFixture fixture;
    const Entity root = fixture.MakeCanvas(Canvas{}, RectTransform{}, Transform{});
    const Entity nested = fixture.MakeCanvas(Canvas{.render_mode = CanvasRenderMode::WorldSpace},
                                             RectTransform{.size_delta = {400.0f, 200.0f}}, Transform{}, root);
    fixture.Update();

    CHECK_FALSE(root.Has<UiWorldCanvas>());
    CHECK_FALSE(nested.Has<UiWorldCanvas>());
    CHECK_FALSE(SDEngine::Scene::IsWorldSpaceUi(fixture.scene, nested.Read<UiLayoutResult>()));
}

TEST_CASE("ui world: overlay is ordered last")
{
    WorldUiFixture fixture;
    const Entity overlay = fixture.MakeCanvas(Canvas{.sorting_order = -5}, RectTransform{}, Transform{});
    const Entity overlay_image = fixture.MakeRect(overlay, RectTransform{});
    overlay_image.Add(SDEngine::Scene::Image{});
    const Entity world = fixture.MakeCanvas(Canvas{.render_mode = CanvasRenderMode::WorldSpace, .sorting_order = 10},
                                            RectTransform{}, Transform{});
    const Entity world_image = fixture.MakeRect(world, RectTransform{});
    world_image.Add(SDEngine::Scene::Image{});
    fixture.Update();

    CHECK(world_image.Read<UiLayoutResult>().draw_order < overlay_image.Read<UiLayoutResult>().draw_order);
    CHECK(SDEngine::Scene::IsWorldSpaceUi(fixture.scene, world_image.Read<UiLayoutResult>()));
    CHECK_FALSE(SDEngine::Scene::IsWorldSpaceUi(fixture.scene, overlay_image.Read<UiLayoutResult>()));
}

TEST_CASE("ui world: moving the canvas keeps child layout ids")
{
    WorldUiFixture fixture;
    const Entity canvas = fixture.MakeTurnedCanvas();
    const Entity child = fixture.MakeRect(canvas, RectTransform{});
    fixture.Update();
    const uint64_t canvas_id = canvas.Read<UiLayoutResult>().layout_id;
    const uint64_t child_id = child.Read<UiLayoutResult>().layout_id;

    canvas.Get<Transform>().local_position.x += 1.0f;
    fixture.Update();
    CHECK(canvas.Read<UiLayoutResult>().layout_id == canvas_id);
    CHECK(child.Read<UiLayoutResult>().layout_id == child_id);
    CheckPoint(canvas.Read<UiWorldCanvas>().center, {2.0f, 2.0f, 5.0f});
}

TEST_CASE("ui world: steady frame does not allocate")
{
    WorldUiFixture fixture;
    const Entity canvas = fixture.MakeTurnedCanvas();
    fixture.MakeRect(canvas, RectTransform{});
    for (int frame = 0; frame < 3; ++frame)
    {
        fixture.Update();
    }
    REQUIRE(canvas.Has<UiWorldCanvas>());

    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    fixture.Update();
    CHECK(SDEngine::Tests::GetThreadAllocationCount() - before == 0);
}

TEST_CASE("ui world: is not hit as screen ui")
{
    WorldUiFixture fixture;
    fixture.scene.SetUiScreenSize(UiScreenSize{400, 300});
    const Entity world = fixture.MakeCanvas(Canvas{.render_mode = CanvasRenderMode::WorldSpace},
                                            RectTransform{.size_delta = {400.0f, 300.0f}}, Transform{});
    const Entity world_image = fixture.MakeRect(world, RectTransform{});
    world_image.Add(SDEngine::Scene::Image{});
    fixture.Update();
    REQUIRE(world.Has<UiWorldCanvas>());
    CHECK(SDEngine::Scene::FindTopRaycastTarget(fixture.scene, {200.0f, 150.0f}) == SDEngine::Guid{});

    // World Space の Canvas があっても、画面の UI は当たる。
    const Entity overlay = fixture.MakeCanvas(Canvas{}, RectTransform{}, Transform{});
    const Entity overlay_image = fixture.MakeRect(overlay, RectTransform{});
    overlay_image.Add(SDEngine::Scene::Image{});
    fixture.Update();
    CHECK(SDEngine::Scene::FindTopRaycastTarget(fixture.scene, {200.0f, 150.0f}) == overlay_image.GetGuid());
}
