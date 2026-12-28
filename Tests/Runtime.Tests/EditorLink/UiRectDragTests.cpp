#include <cmath>
#include <optional>

#include <doctest/doctest.h>

#include "EditorLink/UiHandles.h"
#include "EditorLink/UiPicking.h"
#include "EditorLink/UiRectDrag.h"
#include "EditorLink/UiSceneFixture.h"
#include "Scene/UI/LayoutElement.h"
#include "Scene/UI/UiDrivenAnchors.h"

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
        return ApplyUiDrag(start, handle, Float2{to_local.x - from_local.x, to_local.y - from_local.y}, layout.driven);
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

namespace
{
    using SDEngine::EditorLink::HitTestUiHandles;
    using SDEngine::EditorLink::MakeUiHandleView;
    using SDEngine::Scene::UiDrivenFlags;
    using SDEngine::Tests::MakeUiLayoutChild;
    using SDEngine::Tests::UiLayoutChild;

    UiHandle HitTest(UiSceneFixture& fixture, Entity element, const Float2& point)
    {
        const auto view = MakeUiHandleView(fixture.scene, element.GetGuid());
        REQUIRE(view.has_value());
        return HitTestUiHandles(*view, MakeUiBoardCamera(), UI_VIEW_SIZE, UI_VIEW_SIZE, point.x, point.y);
    }

    // 共通の要素（大きさ 200×100、位置 (0, 0)）を、(40, 30) 動かした結果。
    RectTransform DragDriven(UiHandle handle, UiDrivenFlags driven)
    {
        UiDragStart start;
        start.value = MakeCenteredRect();
        start.size = {200.0f, 100.0f};
        start.parent_size = {800.0f, 800.0f};
        const RectTransform result = ApplyUiDrag(start, handle, Float2{40.0f, 30.0f}, driven);
        CheckVector2(result.anchor_min, {0.5f, 0.5f});
        CheckVector2(result.anchor_max, {0.5f, 0.5f});
        return result;
    }
}

TEST_CASE("ui drag: driven values do not change")
{
    SUBCASE("position and width are driven")
    {
        const UiDrivenFlags driven = UiDrivenFlags::PositionX | UiDrivenFlags::PositionY | UiDrivenFlags::Width;
        const RectTransform inside = DragDriven(UiHandle::Inside, driven);
        CheckVector2(inside.size_delta, {200, 100});
        CheckVector2(inside.anchored_position, {0, 0});
        for (const UiHandle handle : {UiHandle::Top, UiHandle::TopRight})
        {
            const RectTransform result = DragDriven(handle, driven);
            CheckVector2(result.size_delta, {200, 130});
            CheckVector2(result.anchored_position, {0, 0});
        }
    }
    SUBCASE("only the width is driven")
    {
        // 幅が変わらないので、右へ引いても、位置の X は動かない。
        const RectTransform corner = DragDriven(UiHandle::TopRight, UiDrivenFlags::Width);
        CheckVector2(corner.size_delta, {200, 130});
        CheckVector2(corner.anchored_position, {0, 15});
        const RectTransform inside = DragDriven(UiHandle::Inside, UiDrivenFlags::Width);
        CheckVector2(inside.size_delta, {200, 100});
        CheckVector2(inside.anchored_position, {40, 30});
    }
}

TEST_CASE("ui drag: corners stay when one size is free")
{
    UiSceneFixture fixture;
    const UiLayoutChild pair = MakeUiLayoutChild(fixture, fixture.MakeCanvas());
    fixture.Update();

    CHECK(HitTest(fixture, pair.child, {200, 200}) == UiHandle::TopLeft);
    CHECK(HitTest(fixture, pair.child, {600, 200}) == UiHandle::TopRight);
    CHECK(HitTest(fixture, pair.child, {200, 300}) == UiHandle::BottomLeft);
    CHECK(HitTest(fixture, pair.child, {600, 300}) == UiHandle::BottomRight);
    CHECK(HitTest(fixture, pair.child, {400, 200}) == UiHandle::Top);
    CHECK(HitTest(fixture, pair.child, {400, 300}) == UiHandle::Bottom);
    CHECK(HitTest(fixture, pair.child, {200, 250}) == UiHandle::None);
    CHECK(HitTest(fixture, pair.child, {600, 250}) == UiHandle::None);
    CHECK(HitTest(fixture, pair.child, {400, 250}) == UiHandle::None);
}

TEST_CASE("ui drag: fully driven handles are hidden")
{
    UiSceneFixture fixture;
    Entity grid = fixture.MakeRect(fixture.MakeCanvas(), RectTransform{.size_delta = {400.0f, 400.0f}});
    grid.Add(SDEngine::Scene::GridLayoutGroup{});
    const Entity cell = fixture.MakeRect(grid);
    fixture.Update();

    const UiLayoutResult& layout = cell.Read<UiLayoutResult>();
    REQUIRE(layout.rect.size.x > 20.0f);
    REQUIRE(layout.rect.size.y > 20.0f);
    for (int32_t row = 0; row < 3; ++row)
    {
        for (int32_t column = 0; column < 3; ++column)
        {
            CAPTURE(row);
            CAPTURE(column);
            const Float2 canvas_point = SDEngine::EditorLink::LocalToCanvas(
                layout, {layout.rect.min.x + layout.rect.size.x * 0.5f * static_cast<float>(column),
                         layout.rect.min.y + layout.rect.size.y * 0.5f * static_cast<float>(row)});
            const Float2 view_point{canvas_point.x, static_cast<float>(UI_VIEW_SIZE) - canvas_point.y};
            CHECK(HitTest(fixture, cell, view_point) == UiHandle::None);
        }
    }
}

TEST_CASE("ui drag: anchors decided by a part have no handles")
{
    UiSceneFixture fixture;
    // 親は、ビューの x 200〜600、y 200〜600。
    const Entity parent = fixture.MakeRect(fixture.MakeCanvas(), RectTransform{.size_delta = {400.0f, 400.0f}});
    Entity fill = fixture.MakeRect(parent, RectTransform{.size_delta = {0.0f, 0.0f}});
    const Entity background = fixture.MakeRect(parent);
    // 塗りは、親の左半分（ビューの x 200〜400、y 200〜600）。保存したアンカーは、親の中央のまま。
    fill.Add(SDEngine::Scene::UiDrivenAnchors{.anchor_min = {0.0f, 0.0f}, .anchor_max = {0.5f, 1.0f}});
    fixture.Update();

    SUBCASE("no anchor handle is hit")
    {
        CHECK(SDEngine::Scene::HasAny(fill.Read<UiLayoutResult>().driven, UiDrivenFlags::Anchors));
        // 保存したアンカーの所と、部品が決めたアンカーの所。
        const Float2 points[] = {{388, 412}, {412, 412}, {388, 388}, {412, 388}, {400, 400},
                                 {188, 612}, {412, 612}, {188, 188}, {412, 188}};
        for (const Float2& point : points)
        {
            CAPTURE(point.x);
            CAPTURE(point.y);
            CHECK_FALSE(IsAnchor(HitTest(fixture, fill, point)));
        }
        CHECK(HitTest(fixture, fill, {388, 412}) == UiHandle::Inside);
        CHECK(HitTest(fixture, fill, {412, 388}) == UiHandle::None);
    }
    SUBCASE("an anchor drag changes nothing")
    {
        for (const UiHandle handle : {UiHandle::AnchorMinMin, UiHandle::AnchorMaxMax, UiHandle::AnchorAll})
        {
            const RectTransform result = Drag(fixture, fill, handle, {400, 400}, {440, 370});
            CheckVector2(result.anchor_min, {0.5f, 0.5f});
            CheckVector2(result.anchor_max, {0.5f, 0.5f});
            CheckVector2(result.anchored_position, {0, 0});
            CheckVector2(result.size_delta, {0, 0});
        }
    }
    SUBCASE("corner and inside still move, and the rect follows the pointer")
    {
        CHECK(HitTest(fixture, fill, {400, 200}) == UiHandle::TopRight);
        CHECK(HitTest(fixture, fill, {300, 400}) == UiHandle::Inside);
        const RectTransform inside = Drag(fixture, fill, UiHandle::Inside, {300, 400}, {340, 370});
        CheckVector2(inside.anchored_position, {40, 30});
        CheckVector2(inside.size_delta, {0, 0});

        const RectTransform corner = Drag(fixture, fill, UiHandle::TopRight, {400, 200}, {440, 170});
        CheckVector2(corner.anchored_position, {20, 15});
        CheckVector2(corner.size_delta, {40, 30});
        CheckVector2(corner.anchor_min, {0.5f, 0.5f});
        CheckVector2(corner.anchor_max, {0.5f, 0.5f});
        fill.Get<RectTransform>() = corner;
        fixture.Update();
        // 左下は動かず、右上だけが (40, 30) 動く。
        const UiLayoutResult& layout = fill.Read<UiLayoutResult>();
        CheckVector2({layout.world._41 + layout.rect.min.x, layout.world._42 + layout.rect.min.y}, {200, 200});
        CheckVector2(layout.rect.size, {240, 430});
        CHECK(HitTest(fixture, fill, {440, 170}) == UiHandle::TopRight);
    }
    SUBCASE("a sibling that no part decides keeps its anchor handles")
    {
        CHECK(background.Read<UiLayoutResult>().driven == UiDrivenFlags::None);
        CHECK(HitTest(fixture, background, {388, 412}) == UiHandle::AnchorMinMin);
        CHECK(HitTest(fixture, background, {412, 388}) == UiHandle::AnchorMaxMax);
        CHECK(HitTest(fixture, background, {400, 400}) == UiHandle::AnchorAll);
    }
}

TEST_CASE("ui drag: ignored child still moves")
{
    UiSceneFixture fixture;
    UiLayoutChild pair = MakeUiLayoutChild(fixture, fixture.MakeCanvas());
    pair.child.Add(SDEngine::Scene::LayoutElement{.ignore_layout = true});
    fixture.Update();

    CHECK(HitTest(fixture, pair.child, {450, 420}) == UiHandle::Inside);
    const RectTransform result = Drag(fixture, pair.child, UiHandle::Inside, {450, 420}, {480, 400});

    CheckVector2(result.anchored_position, {37, 29});
    CheckVector2(result.size_delta, {200, 100});
}
