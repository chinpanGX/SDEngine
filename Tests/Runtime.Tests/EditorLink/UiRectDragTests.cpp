#include <cmath>
#include <optional>

#include <doctest/doctest.h>

#include "EditorLink/UiPicking.h"
#include "EditorLink/UiRectDrag.h"
#include "EditorLink/UiSceneFixture.h"

// UI のつまみのドラッグ。ビューの px の動きを板に当て、Rect Transform の値を手で求めた値と比べる。
namespace
{
    using SDEngine::Float2;
    using SDEngine::Quaternion;
    using SDEngine::Vector2;
    using SDEngine::EditorLink::ApplyUiDrag;
    using SDEngine::EditorLink::CanvasToLocal;
    using SDEngine::EditorLink::ComputeViewRay;
    using SDEngine::EditorLink::IntersectCanvasPlane;
    using SDEngine::EditorLink::UiDragStart;
    using SDEngine::EditorLink::UiHandle;
    using SDEngine::Scene::Entity;
    using SDEngine::Scene::RectTransform;
    using SDEngine::Scene::Transform;
    using SDEngine::Scene::UiLayoutResult;
    using SDEngine::Tests::MakeCenteredRect;
    using SDEngine::Tests::MakeUiBoardCamera;
    using SDEngine::Tests::UI_VIEW_SIZE;
    using SDEngine::Tests::UiSceneFixture;

    constexpr float TOLERANCE = 0.01f;
    const Quaternion QUARTER_TURN_Z{0.0f, 0.0f, 0.70710678f, 0.70710678f};

    bool IsAnchor(UiHandle handle)
    {
        return handle >= UiHandle::AnchorMinMin;
    }

    // ビューの px を、layout の局所座標に直す。
    Float2 ToLocal(const UiLayoutResult& layout, const Float2& view_point)
    {
        const auto ray = ComputeViewRay(MakeUiBoardCamera(), UI_VIEW_SIZE, UI_VIEW_SIZE, view_point.x, view_point.y);
        const std::optional<Float2> canvas_point = IntersectCanvasPlane(ray);
        REQUIRE(canvas_point.has_value());
        const std::optional<Float2> local = CanvasToLocal(layout, *canvas_point);
        REQUIRE(local.has_value());
        return *local;
    }

    // element のつまみを、ビューの px で from から to へ動かした結果。
    RectTransform Drag(UiSceneFixture& fixture, Entity element, UiHandle handle, const Float2& from, const Float2& to)
    {
        const Entity parent = *fixture.scene.FindEntity(element.Read<SDEngine::Scene::Parent>().parent);
        const UiLayoutResult& layout = element.Read<UiLayoutResult>();
        const UiLayoutResult& parent_layout = parent.Read<UiLayoutResult>();
        const Transform& transform = element.Read<Transform>();

        UiDragStart start;
        start.value = element.Read<RectTransform>();
        start.size = {layout.rect.size.x, layout.rect.size.y};
        start.parent_size = {parent_layout.rect.size.x, parent_layout.rect.size.y};
        start.rotation = {transform.local_rotation.x, transform.local_rotation.y, transform.local_rotation.z,
                          transform.local_rotation.w};
        start.scale = {transform.local_scale.x, transform.local_scale.y, transform.local_scale.z};

        // アンカーは親の中の割合なので、親の局所座標で測る。
        const UiLayoutResult& space = IsAnchor(handle) ? parent_layout : layout;
        const Float2 from_local = ToLocal(space, from);
        const Float2 to_local = ToLocal(space, to);
        return ApplyUiDrag(start, handle, Float2{to_local.x - from_local.x, to_local.y - from_local.y});
    }

    void CheckVector2(const Vector2& actual, const Vector2& expected)
    {
        CHECK(std::abs(actual.x - expected.x) <= TOLERANCE);
        CHECK(std::abs(actual.y - expected.y) <= TOLERANCE);
    }

    struct EdgeCase
    {
        const char* name;
        UiHandle handle;
        Float2 from;
        Float2 to;
        Vector2 size_delta;
        Vector2 anchored_position;
    };
}

TEST_CASE("ui drag: edges, corners and inside match the hand calculation")
{
    const EdgeCase cases[] = {
        {"right", UiHandle::Right, {500, 400}, {540, 400}, {240, 100}, {20, 0}},
        {"left", UiHandle::Left, {300, 400}, {260, 400}, {240, 100}, {-20, 0}},
        {"top", UiHandle::Top, {400, 350}, {400, 320}, {200, 130}, {0, 15}},
        {"bottom", UiHandle::Bottom, {400, 450}, {400, 480}, {200, 130}, {0, -15}},
        {"top right", UiHandle::TopRight, {500, 350}, {540, 320}, {240, 130}, {20, 15}},
        {"top left", UiHandle::TopLeft, {300, 350}, {260, 320}, {240, 130}, {-20, 15}},
        {"bottom left", UiHandle::BottomLeft, {300, 450}, {260, 480}, {240, 130}, {-20, -15}},
        {"bottom right", UiHandle::BottomRight, {500, 450}, {540, 480}, {240, 130}, {20, -15}},
        {"inside", UiHandle::Inside, {450, 420}, {490, 390}, {200, 100}, {40, 30}},
    };
    for (const EdgeCase& item : cases)
    {
        CAPTURE(item.name);
        UiSceneFixture fixture;
        const Entity element = fixture.MakeImage(fixture.MakeCanvas());
        fixture.Update();

        const RectTransform result = Drag(fixture, element, item.handle, item.from, item.to);

        CheckVector2(result.size_delta, item.size_delta);
        CheckVector2(result.anchored_position, item.anchored_position);
        CheckVector2(result.anchor_min, {0.5f, 0.5f});
        CheckVector2(result.anchor_max, {0.5f, 0.5f});
        CheckVector2(result.pivot, {0.5f, 0.5f});
    }
}

TEST_CASE("ui drag: size stops at zero")
{
    UiSceneFixture fixture;
    const Entity element = fixture.MakeImage(fixture.MakeCanvas());
    fixture.Update();

    const RectTransform result = Drag(fixture, element, UiHandle::Right, {500, 400}, {200, 400});

    CheckVector2(result.size_delta, {0, 100});
    CheckVector2(result.anchored_position, {-100, 0});
}

TEST_CASE("ui drag: rotated right edge")
{
    UiSceneFixture fixture;
    const Entity element =
        fixture.MakeImage(fixture.MakeCanvas(), MakeCenteredRect(), Transform{.local_rotation = QUARTER_TURN_Z});
    fixture.Update();

    // 回すと、右の辺はビューの上（y 300）に出る。
    const RectTransform result = Drag(fixture, element, UiHandle::Right, {400, 300}, {400, 260});

    CheckVector2(result.size_delta, {240, 100});
    CheckVector2(result.anchored_position, {0, 20});
}

TEST_CASE("ui drag: canvas scale two")
{
    UiSceneFixture fixture;
    const Entity element = fixture.MakeImage(fixture.MakeCanvasWithScaleTwo());
    fixture.Update();

    const RectTransform result = Drag(fixture, element, UiHandle::Right, {600, 400}, {640, 400});

    CheckVector2(result.size_delta, {220, 100});
    CheckVector2(result.anchored_position, {10, 0});
}

TEST_CASE("ui drag: pivot at the left edge")
{
    UiSceneFixture fixture;
    RectTransform rect = MakeCenteredRect();
    rect.pivot = {0.0f, 0.5f};
    rect.anchored_position = {-100.0f, 0.0f};
    const Entity element = fixture.MakeImage(fixture.MakeCanvas(), rect);
    fixture.Update();

    const RectTransform result = Drag(fixture, element, UiHandle::Right, {500, 400}, {540, 400});

    CheckVector2(result.size_delta, {240, 100});
    CheckVector2(result.anchored_position, {-100, 0});
}

TEST_CASE("ui drag: all anchors move together")
{
    UiSceneFixture fixture;
    const Entity element = fixture.MakeImage(fixture.MakeCanvas());
    fixture.Update();

    const RectTransform result = Drag(fixture, element, UiHandle::AnchorAll, {400, 400}, {480, 400});

    CheckVector2(result.anchor_min, {0.6f, 0.5f});
    CheckVector2(result.anchor_max, {0.6f, 0.5f});
    CheckVector2(result.anchored_position, {-80, 0});
    CheckVector2(result.size_delta, {200, 100});
}

TEST_CASE("ui drag: anchor max alone")
{
    UiSceneFixture fixture;
    const Entity element = fixture.MakeImage(fixture.MakeCanvas());
    fixture.Update();

    const RectTransform result = Drag(fixture, element, UiHandle::AnchorMaxMax, {400, 400}, {480, 400});

    CheckVector2(result.anchor_min, {0.5f, 0.5f});
    CheckVector2(result.anchor_max, {0.6f, 0.5f});
    CheckVector2(result.size_delta, {120, 100});
    CheckVector2(result.anchored_position, {-40, 0});
}

TEST_CASE("ui drag: anchor min stops at max")
{
    UiSceneFixture fixture;
    const Entity element = fixture.MakeImage(fixture.MakeCanvas());
    fixture.Update();

    const RectTransform result = Drag(fixture, element, UiHandle::AnchorMinMin, {400, 400}, {600, 400});

    CHECK(result.anchor_min == Vector2{0.5f, 0.5f});
    CHECK(result.anchor_max == Vector2{0.5f, 0.5f});
    CHECK(result.anchored_position == Vector2{0.0f, 0.0f});
    CHECK(result.size_delta == Vector2{200.0f, 100.0f});
}

TEST_CASE("ui drag: anchor max stops at min")
{
    UiSceneFixture fixture;
    const Entity element = fixture.MakeImage(fixture.MakeCanvas());
    fixture.Update();

    const RectTransform result = Drag(fixture, element, UiHandle::AnchorMaxMax, {400, 400}, {400, 600});

    CHECK(result.anchor_max == Vector2{0.5f, 0.5f});
    CHECK(result.size_delta == Vector2{200.0f, 100.0f});
}

TEST_CASE("ui drag: anchors stay inside the parent")
{
    UiSceneFixture fixture;
    const Entity element = fixture.MakeImage(fixture.MakeCanvas());
    fixture.Update();

    // 板の右の外まで動かす。
    const RectTransform result = Drag(fixture, element, UiHandle::AnchorAll, {200, 400}, {700, 400});

    CheckVector2(result.anchor_min, {1.0f, 0.5f});
    CheckVector2(result.anchor_max, {1.0f, 0.5f});
    CheckVector2(result.anchored_position, {-400, 0});
}

TEST_CASE("ui drag: zero parent size keeps the anchors finite")
{
    UiDragStart start;
    start.value = MakeCenteredRect();
    start.size = {200.0f, 100.0f};
    start.parent_size = {0.0f, 0.0f};

    const RectTransform result = ApplyUiDrag(start, UiHandle::AnchorAll, Float2{80.0f, 80.0f});

    CHECK(result.anchor_min == Vector2{0.5f, 0.5f});
    CHECK(result.anchored_position == Vector2{0.0f, 0.0f});
}
