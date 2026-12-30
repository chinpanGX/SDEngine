#include <cmath>
#include <optional>

#include <doctest/doctest.h>

#include "EditorLink/UiPicking.h"
#include "EditorLink/UiSceneFixture.h"
#include "Scene/UI/RectMask2D.h"
#include "Scene/TransformSystem.h"
#include "Scene/UI/Text.h"
#include "Scene/UI/UiGraphicTint.h"

// Scene View のクリックで UI を選ぶ。期待値は、共通の準備から手で求めた。
namespace
{
    using SDEngine::Float2;
    using SDEngine::Guid;
    using SDEngine::Quaternion;
    using SDEngine::EditorLink::CanvasToLocal;
    using SDEngine::EditorLink::ComputeViewRay;
    using SDEngine::EditorLink::IntersectCanvasPlane;
    using SDEngine::EditorLink::PickUi;
    using SDEngine::Scene::Canvas;
    using SDEngine::Scene::Entity;
    using SDEngine::Scene::RectTransform;
    using SDEngine::Scene::Transform;
    using SDEngine::Scene::UiLayoutResult;
    using SDEngine::Tests::MakeCenteredRect;
    using SDEngine::Tests::MakeUiBoardCamera;
    using SDEngine::Tests::UI_VIEW_SIZE;
    using SDEngine::Tests::UiSceneFixture;

    const Quaternion QUARTER_TURN_Z{0.0f, 0.0f, 0.70710678f, 0.70710678f};
    const Quaternion QUARTER_TURN_Y{0.0f, 0.70710678f, 0.0f, 0.70710678f};
    // Y 軸の 60 度。
    const Quaternion TILT_Y_60{0.0f, 0.5f, 0.0f, 0.8660254f};

    std::optional<Guid> PickAt(UiSceneFixture& fixture, float x, float y)
    {
        return PickUi(fixture.scene, MakeUiBoardCamera(), UI_VIEW_SIZE, UI_VIEW_SIZE, x, y);
    }
}

TEST_CASE("ui picking: front element wins")
{
    UiSceneFixture fixture;
    const Entity canvas = fixture.MakeCanvas();
    fixture.MakeImage(canvas);
    const Entity front = fixture.MakeImage(canvas);
    fixture.Update();

    CHECK(PickAt(fixture, 400.0f, 400.0f) == front.GetGuid());
    // 四角の外。
    CHECK_FALSE(PickAt(fixture, 290.0f, 400.0f).has_value());
    CHECK_FALSE(PickAt(fixture, 400.0f, 460.0f).has_value());
}

TEST_CASE("ui picking: sort order beats hierarchy")
{
    UiSceneFixture fixture;
    const Entity first_canvas = fixture.MakeCanvas(Canvas{.sorting_order = 1});
    const Entity second_canvas = fixture.MakeCanvas();
    const Entity on_first = fixture.MakeImage(first_canvas);
    fixture.MakeImage(second_canvas);
    fixture.Update();

    CHECK(PickAt(fixture, 400.0f, 400.0f) == on_first.GetGuid());
}

TEST_CASE("ui picking: rotated element uses its own axes")
{
    UiSceneFixture fixture;
    const Entity canvas = fixture.MakeCanvas();
    const Entity element = fixture.MakeImage(canvas, MakeCenteredRect(), Transform{.local_rotation = QUARTER_TURN_Z});
    fixture.Update();

    // 回すと、ビューの x 350〜450、y 300〜500 に出る。
    CHECK(PickAt(fixture, 400.0f, 310.0f) == element.GetGuid());
    CHECK_FALSE(PickAt(fixture, 310.0f, 400.0f).has_value());
}

TEST_CASE("ui picking: tilted element is hit where it is drawn")
{
    UiSceneFixture fixture;
    const Entity canvas = fixture.MakeCanvas();
    const Entity element = fixture.MakeImage(canvas, MakeCenteredRect(), Transform{.local_rotation = TILT_Y_60});
    fixture.Update();

    // 板に投影すると、幅が cos 60° の半分になる（x 350〜450）。
    CHECK(PickAt(fixture, 440.0f, 400.0f) == element.GetGuid());
    CHECK_FALSE(PickAt(fixture, 470.0f, 400.0f).has_value());
}

TEST_CASE("ui picking: canvas scale is applied")
{
    UiSceneFixture fixture;
    const Entity canvas = fixture.MakeCanvasWithScaleTwo();
    const Entity element = fixture.MakeImage(canvas);
    fixture.Update();
    REQUIRE(element.Read<UiLayoutResult>().scale_factor == doctest::Approx(2.0f));

    // 400×200 px になり、x 200〜600 に出る。
    CHECK(PickAt(fixture, 590.0f, 400.0f) == element.GetGuid());
    CHECK_FALSE(PickAt(fixture, 610.0f, 400.0f).has_value());
}

TEST_CASE("ui picking: hidden and empty elements are skipped")
{
    UiSceneFixture fixture;
    SUBCASE("invisible")
    {
        const Entity canvas = fixture.MakeCanvas(Canvas{.enabled = false});
        const Entity element = fixture.MakeImage(canvas);
        fixture.Update();
        REQUIRE_FALSE(element.Read<UiLayoutResult>().visible);
    }
    SUBCASE("zero size")
    {
        fixture.MakeImage(fixture.MakeCanvas(), RectTransform{.size_delta = {0.0f, 100.0f}});
    }
    SUBCASE("negative size")
    {
        fixture.MakeImage(fixture.MakeCanvas(), RectTransform{.size_delta = {200.0f, -100.0f}});
    }
    SUBCASE("nothing to draw")
    {
        fixture.MakeRect(fixture.MakeCanvas());
    }
    SUBCASE("disabled image and text")
    {
        Entity element = fixture.MakeRect(fixture.MakeCanvas());
        element.Add(SDEngine::Scene::Image{.enabled = false});
        element.Add(SDEngine::Scene::Text{.enabled = false});
    }
    fixture.Update();

    CHECK_FALSE(PickAt(fixture, 400.0f, 400.0f).has_value());
}

TEST_CASE("ui picking: hidden graphic lets the element behind be picked")
{
    UiSceneFixture fixture;
    const Entity canvas = fixture.MakeCanvas();
    const Entity behind = fixture.MakeImage(canvas);
    Entity front = fixture.MakeImage(canvas);
    fixture.Update();
    REQUIRE(PickAt(fixture, 400.0f, 400.0f) == front.GetGuid());

    // Is On が偽の Toggle の印と同じ状態。
    front.Add(SDEngine::Scene::UiGraphicTint{.is_hidden = true});

    CHECK(PickAt(fixture, 400.0f, 400.0f) == behind.GetGuid());
}

TEST_CASE("ui picking: text is picked like an image")
{
    UiSceneFixture fixture;
    Entity element = fixture.MakeRect(fixture.MakeCanvas());
    element.Add(SDEngine::Scene::Text{});
    fixture.Update();

    CHECK(PickAt(fixture, 400.0f, 400.0f) == element.GetGuid());
}

TEST_CASE("ui picking: parallel ray and zero scale hit nothing")
{
    UiSceneFixture fixture;
    const Entity canvas = fixture.MakeCanvas();
    SUBCASE("perpendicular to the board")
    {
        const Entity element =
            fixture.MakeImage(canvas, MakeCenteredRect(), Transform{.local_rotation = QUARTER_TURN_Y});
        fixture.Update();
        CHECK_FALSE(CanvasToLocal(element.Read<UiLayoutResult>(), Float2{400.0f, 400.0f}).has_value());
        CHECK_FALSE(PickAt(fixture, 400.0f, 400.0f).has_value());
    }
    SUBCASE("zero scale")
    {
        const Entity element =
            fixture.MakeImage(canvas, MakeCenteredRect(), Transform{.local_scale = {0.0f, 0.0f, 0.0f}});
        fixture.Update();
        CHECK_FALSE(CanvasToLocal(element.Read<UiLayoutResult>(), Float2{400.0f, 400.0f}).has_value());
        CHECK_FALSE(PickAt(fixture, 400.0f, 400.0f).has_value());
    }
    SUBCASE("ray along the board")
    {
        const Entity element = fixture.MakeImage(canvas);
        fixture.Update();
        SDEngine::RenderPipeline::Camera camera = SDEngine::Tests::MakeUiBoardCamera();
        // +X を向く。中央の光線は、板と平行になる。
        camera.rotation = {0.0f, 0.70710678f, 0.0f, 0.70710678f};
        const auto ray = ComputeViewRay(camera, UI_VIEW_SIZE, UI_VIEW_SIZE, 400.0f, 400.0f);
        CHECK_FALSE(IntersectCanvasPlane(ray).has_value());
        CHECK_FALSE(PickUi(fixture.scene, camera, UI_VIEW_SIZE, UI_VIEW_SIZE, 400.0f, 400.0f).has_value());
        (void)element;
    }
    SUBCASE("board behind the camera")
    {
        fixture.MakeImage(canvas);
        fixture.Update();
        SDEngine::RenderPipeline::Camera camera = SDEngine::Tests::MakeUiBoardCamera();
        camera.position.z = 400.0f;
        CHECK_FALSE(PickUi(fixture.scene, camera, UI_VIEW_SIZE, UI_VIEW_SIZE, 400.0f, 400.0f).has_value());
    }
}

TEST_CASE("ui picking: zero scale factor hits nothing")
{
    const UiLayoutResult layout{.scale_factor = 0.0f};
    CHECK_FALSE(CanvasToLocal(layout, Float2{0.0f, 0.0f}).has_value());
    CHECK_FALSE(CanvasToLocal(layout, Float2{10.0f, 10.0f}).has_value());
}

TEST_CASE("ui picking: view pixel maps to the board")
{
    const auto ray = ComputeViewRay(MakeUiBoardCamera(), UI_VIEW_SIZE, UI_VIEW_SIZE, 500.0f, 350.0f);
    const std::optional<Float2> point = IntersectCanvasPlane(ray);
    REQUIRE(point.has_value());
    CHECK(std::abs(point->x - 500.0f) <= 0.01f);
    CHECK(std::abs(point->y - 450.0f) <= 0.01f);
}

// Rect Mask 2D。枠は中央の 200×100（板の X 300〜500、Y 350〜450）。子は、右へ 100 ずらした 200×100。
namespace
{
    Entity MakeMaskedChild(UiSceneFixture& fixture, Entity canvas)
    {
        const Entity frame = fixture.MakeRect(canvas);
        frame.Add(SDEngine::Scene::RectMask2D{});
        return fixture.MakeImage(frame,
                                 RectTransform{.anchored_position = {100.0f, 0.0f}, .size_delta = {200.0f, 100.0f}});
    }
}

TEST_CASE("ui picking: clipped ui is not picked")
{
    UiSceneFixture fixture;
    const Entity child = MakeMaskedChild(fixture, fixture.MakeCanvas());
    fixture.Update();

    // 子は X 400〜600。枠の右の辺の 500 から先は、切り取られて見えない。
    CHECK(PickAt(fixture, 450.0f, 400.0f) == child.GetGuid());
    CHECK_FALSE(PickAt(fixture, 550.0f, 400.0f).has_value());
}

TEST_CASE("ui picking: clip uses the canvas scale")
{
    UiSceneFixture fixture;
    const Entity child = MakeMaskedChild(fixture, fixture.MakeCanvasWithScaleTwo());
    fixture.Update();

    // 枠は X 200〜600、子は X 400〜800 の px。px のまま切り取る四角（UI の単位）と比べると、590 が外になる。
    CHECK(PickAt(fixture, 590.0f, 400.0f) == child.GetGuid());
    CHECK_FALSE(PickAt(fixture, 700.0f, 400.0f).has_value());
}

TEST_CASE("ui picking: visible ui outside a rotated mask is picked")
{
    UiSceneFixture fixture;
    const Entity canvas = fixture.MakeCanvas();
    // Z まわりの 30 度。切り取る四角は X 381.70〜418.30、Y 331.70〜468.30 で、回した枠の外にはみ出す。
    const Entity frame = fixture.MakeRect(canvas, RectTransform{.size_delta = {100.0f, 100.0f}},
                                          Transform{.local_rotation = {0.0f, 0.0f, 0.25881905f, 0.96592583f}});
    frame.Add(SDEngine::Scene::RectMask2D{});
    const Entity child = fixture.MakeImage(frame, RectTransform{.size_delta = {300.0f, 300.0f}});
    fixture.Update();

    // ビューの y 465 は、板の y 335。回した枠の外だが、切り取られずに見えている。
    CHECK(PickAt(fixture, 400.0f, 465.0f) == child.GetGuid());
}

TEST_CASE("ui picking: world ui is not on the board")
{
    UiSceneFixture fixture;
    const Entity world = fixture.MakeCanvas(Canvas{.render_mode = SDEngine::Scene::CanvasRenderMode::WorldSpace});
    world.Add(RectTransform{.size_delta = {800.0f, 800.0f}});
    fixture.MakeImage(world);
    // World Space の配置は LocalToWorld を読む。
    SDEngine::Scene::UpdateTransforms(fixture.scene);
    fixture.Update();
    CHECK_FALSE(PickAt(fixture, 400.0f, 400.0f).has_value());

    // World Space の Canvas があっても、画面の UI は選べる。
    const Entity overlay = fixture.MakeCanvas();
    const Entity on_overlay = fixture.MakeImage(overlay);
    SDEngine::Scene::UpdateTransforms(fixture.scene);
    fixture.Update();
    CHECK(PickAt(fixture, 400.0f, 400.0f) == on_overlay.GetGuid());
}

TEST_CASE("ui picking: world ui is left to the id buffer")
{
    UiSceneFixture fixture;
    // 板のカメラ (400, 400, -400) の 4 m 前に、Y に 60 度回した 400 x 200 の Canvas。
    // 要素（100 x 50、横に 50）は、ビューの x 500〜576、y 400 に出る。
    const Entity world = fixture.Make(std::nullopt, {.local_position = {400.0f, 400.0f, -396.0f},
                                                     .local_rotation = {0.0f, 0.5f, 0.0f, 0.8660254f},
                                                     .local_scale = {0.02f, 0.02f, 0.02f}});
    world.Add(RectTransform{.size_delta = {400.0f, 200.0f}});
    world.Add(Canvas{.render_mode = SDEngine::Scene::CanvasRenderMode::WorldSpace});
    fixture.MakeImage(world, RectTransform{.anchored_position = {50.0f, 0.0f}, .size_delta = {100.0f, 50.0f}});
    SDEngine::Scene::UpdateTransforms(fixture.scene);
    fixture.Update();
    // 3D の物に隠れるかは深度で決まるので、ここでは選ばない。
    CHECK_FALSE(PickAt(fixture, 560.0f, 400.0f).has_value());

    // 同じ点に出る板の UI（ビューの x 200〜600）。
    const Entity overlay = fixture.MakeCanvas();
    const Entity on_overlay = fixture.MakeImage(overlay, RectTransform{.size_delta = {400.0f, 100.0f}});
    SDEngine::Scene::UpdateTransforms(fixture.scene);
    fixture.Update();
    CHECK(PickAt(fixture, 560.0f, 400.0f) == on_overlay.GetGuid());
}
