#include <array>
#include <cmath>
#include <initializer_list>
#include <limits>
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Common/AllocationCounter.h"
#include "Common/TestGuid.h"
#include "Core/Log.h"
#include "Core/TaskScheduler.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/EntityInfo.h"
#include "Scene/Hierarchy.h"
#include "Scene/Scene.h"
#include "Scene/SceneDigest.h"
#include "Scene/SceneLoader.h"
#include "Scene/SceneWriter.h"
#include "Scene/SystemRegistry.h"
#include "Scene/SystemRunner.h"
#include "Scene/SystemSchedule.h"
#include "Scene/Transform.h"
#include "Scene/UI/Canvas.h"
#include "Scene/UI/CanvasScaler.h"
#include "Scene/UI/RectTransform.h"
#include "Scene/UI/UiLayoutMath.h"
#include "Scene/UI/UiLayoutResult.h"
#include "Scene/UI/UiLayoutSystem.h"

// Canvas と Rect Transform の配置。期待値は、仕様の式を手で計算した値。
namespace
{
    using SDEngine::Quaternion;
    using SDEngine::Vector2;
    using SDEngine::Vector3;
    using SDEngine::Scene::Canvas;
    using SDEngine::Scene::CanvasScaleMode;
    using SDEngine::Scene::CanvasScaler;
    using SDEngine::Scene::ComputeCanvasScale;
    using SDEngine::Scene::ComputeUiRect;
    using SDEngine::Scene::Entity;
    using SDEngine::Scene::EntityInfo;
    using SDEngine::Scene::RectTransform;
    using SDEngine::Scene::Transform;
    using SDEngine::Scene::UiLayoutResult;
    using SDEngine::Scene::UiLayoutSystem;
    using SDEngine::Scene::UiRect;
    using SDEngine::Scene::UiScreenSize;
    using SDEngine::Tests::TestGuid;

    constexpr double RECT_TOLERANCE = 0.01;
    constexpr double SCALE_TOLERANCE = 0.0001;
    // Z 軸の 90 度。
    const Quaternion QUARTER_TURN_Z{0.0f, 0.0f, 0.70710678f, 0.70710678f};

    struct UiFixture
    {
        SDEngine::Scene::Scene scene;
        UiLayoutSystem system;
        uint32_t next_id = 1;

        // parent の最後の子として作る。
        Entity Make(std::optional<Entity> parent = std::nullopt, bool with_defaults = true)
        {
            Entity entity = *this->scene.CreateEntity(TestGuid(this->next_id++));
            if (with_defaults)
            {
                entity.Add(EntityInfo{});
                entity.Add(Transform{});
            }
            if (parent)
            {
                this->Attach(entity, *parent);
            }
            return entity;
        }

        void Attach(Entity child, Entity parent)
        {
            const uint32_t index = parent.Has<SDEngine::Scene::Children>()
                                       ? static_cast<uint32_t>(parent.Read<SDEngine::Scene::Children>().children.size())
                                       : 0;
            REQUIRE(this->scene.SetParent(child, parent, index).has_value());
        }

        Entity MakeCanvas(std::optional<Entity> parent = std::nullopt, int32_t sorting_order = 0)
        {
            Entity entity = this->Make(parent);
            entity.Add(Canvas{.sorting_order = sorting_order});
            return entity;
        }

        Entity MakeRect(Entity parent, const RectTransform& rect = {})
        {
            Entity entity = this->Make(parent);
            entity.Add(rect);
            return entity;
        }

        void SetScreen(uint32_t width, uint32_t height)
        {
            this->scene.SetUiScreenSize(UiScreenSize{width, height});
        }

        void Update()
        {
            this->system.Update(this->scene);
        }
    };

    Vector3 WorldOrigin(Entity entity)
    {
        const auto& world = entity.Read<UiLayoutResult>().world;
        return {world._41, world._42, world._43};
    }

    void CheckVector3(const Vector3& actual, const Vector3& expected)
    {
        CHECK(std::abs(actual.x - expected.x) <= RECT_TOLERANCE);
        CHECK(std::abs(actual.y - expected.y) <= RECT_TOLERANCE);
        CHECK(std::abs(actual.z - expected.z) <= RECT_TOLERANCE);
    }

    void CheckVector2(const Vector2& actual, const Vector2& expected)
    {
        CHECK(std::abs(actual.x - expected.x) <= RECT_TOLERANCE);
        CHECK(std::abs(actual.y - expected.y) <= RECT_TOLERANCE);
    }

    // 親の左下から見た、四角の左下。
    Vector2 LowerLeftInParent(const UiRect& parent, const RectTransform& value)
    {
        const auto placement = ComputeUiRect(parent, value);
        return {placement.position.x + placement.rect.min.x - parent.min.x,
                placement.position.y + placement.rect.min.y - parent.min.y};
    }

    // 400 x 300 で pivot が中央の親。
    constexpr UiRect PARENT_RECT{{-200.0f, -150.0f}, {400.0f, 300.0f}};

    RectTransform CenteredRect(const Vector2& anchored_position)
    {
        RectTransform rect;
        rect.anchored_position = anchored_position;
        return rect;
    }

    CanvasScaler ScreenSizeScaler(float match)
    {
        CanvasScaler scaler;
        scaler.ui_scale_mode = CanvasScaleMode::ScaleWithScreenSize;
        scaler.match_width_or_height = match;
        return scaler;
    }

    struct UiWarningCapture
    {
        std::vector<std::string> messages;
        SDEngine::LogSinkHandle handle;

        UiWarningCapture()
            : handle(SDEngine::AddLogSink([this](const SDEngine::LogEntry& entry) {
                  if (entry.level == SDEngine::LogLevel::Warning && entry.category == "UI")
                  {
                      this->messages.push_back(entry.message);
                  }
              }))
        {
        }

        ~UiWarningCapture()
        {
            SDEngine::RemoveLogSink(this->handle);
        }
    };
}

TEST_CASE("ui layout: nine anchors match hand computed rects")
{
    struct Case
    {
        Vector2 anchor;
        Vector2 lower_left;
    };
    const std::array<Case, 9> cases = {{
        {{0.0f, 0.0f}, {-40.0f, -45.0f}},
        {{0.5f, 0.0f}, {160.0f, -45.0f}},
        {{1.0f, 0.0f}, {360.0f, -45.0f}},
        {{0.0f, 0.5f}, {-40.0f, 105.0f}},
        {{0.5f, 0.5f}, {160.0f, 105.0f}},
        {{1.0f, 0.5f}, {360.0f, 105.0f}},
        {{0.0f, 1.0f}, {-40.0f, 255.0f}},
        {{0.5f, 1.0f}, {160.0f, 255.0f}},
        {{1.0f, 1.0f}, {360.0f, 255.0f}},
    }};
    for (const Case& item : cases)
    {
        CAPTURE(item.anchor.x);
        CAPTURE(item.anchor.y);
        RectTransform rect;
        rect.anchor_min = item.anchor;
        rect.anchor_max = item.anchor;
        rect.size_delta = {100.0f, 50.0f};
        rect.anchored_position = {10.0f, -20.0f};
        CheckVector2(LowerLeftInParent(PARENT_RECT, rect), item.lower_left);
        CheckVector2(ComputeUiRect(PARENT_RECT, rect).rect.size, {100.0f, 50.0f});
    }
}

TEST_CASE("ui layout: stretched rect follows the parent")
{
    RectTransform rect;
    rect.anchor_min = {0.0f, 0.0f};
    rect.anchor_max = {1.0f, 1.0f};
    rect.size_delta = {-20.0f, -40.0f};
    rect.anchored_position = {5.0f, 10.0f};
    CheckVector2(LowerLeftInParent(PARENT_RECT, rect), {15.0f, 30.0f});
    CheckVector2(ComputeUiRect(PARENT_RECT, rect).rect.size, {380.0f, 260.0f});
}

TEST_CASE("ui layout: pivot moves the rect, not the anchor")
{
    RectTransform rect;
    rect.anchor_min = {0.0f, 0.0f};
    rect.anchor_max = {0.0f, 0.0f};
    rect.size_delta = {100.0f, 50.0f};
    rect.pivot = {0.0f, 0.0f};
    CheckVector2(LowerLeftInParent(PARENT_RECT, rect), {0.0f, 0.0f});
    rect.pivot = {1.0f, 1.0f};
    CheckVector2(LowerLeftInParent(PARENT_RECT, rect), {-100.0f, -50.0f});
}

TEST_CASE("ui layout: nested rects accumulate")
{
    UiFixture fixture;
    fixture.SetScreen(400, 300);
    const Entity canvas = fixture.MakeCanvas();
    RectTransform parent_rect;
    parent_rect.size_delta = {200.0f, 100.0f};
    const Entity parent = fixture.MakeRect(canvas, parent_rect);
    RectTransform child_rect;
    child_rect.anchor_min = {0.0f, 0.0f};
    child_rect.anchor_max = {0.0f, 0.0f};
    child_rect.size_delta = {20.0f, 10.0f};
    child_rect.pivot = {0.0f, 0.0f};
    const Entity child = fixture.MakeRect(parent, child_rect);
    fixture.Update();
    REQUIRE(child.Has<UiLayoutResult>());
    CheckVector3(WorldOrigin(child), {100.0f, 100.0f, 0.0f});
    CheckVector2(child.Read<UiLayoutResult>().rect.size, {20.0f, 10.0f});
}

TEST_CASE("ui layout: rotation and scale of the parent reach the child")
{
    UiFixture fixture;
    fixture.SetScreen(400, 300);
    const Entity canvas = fixture.MakeCanvas();
    const Entity parent = fixture.MakeRect(canvas);
    parent.Get<Transform>().local_rotation = QUARTER_TURN_Z;
    parent.Get<Transform>().local_scale = {2.0f, 2.0f, 2.0f};
    const Entity child = fixture.MakeRect(parent, CenteredRect({10.0f, 0.0f}));
    fixture.Update();
    REQUIRE(child.Has<UiLayoutResult>());
    CheckVector3(WorldOrigin(child), {200.0f, 170.0f, 0.0f});
}

TEST_CASE("ui layout: canvas scale matches the logarithmic blend")
{
    struct Case
    {
        UiScreenSize screen;
        float match;
        double expected;
    };
    const std::array<Case, 9> cases = {{
        {{1280, 720}, 0.0f, 0.666667},
        {{1280, 720}, 0.5f, 0.666667},
        {{1280, 720}, 1.0f, 0.666667},
        {{1920, 1080}, 0.0f, 1.0},
        {{1920, 1080}, 0.5f, 1.0},
        {{1920, 1080}, 1.0f, 1.0},
        {{2560, 1080}, 0.0f, 1.333333},
        {{2560, 1080}, 0.5f, 1.154701},
        {{2560, 1080}, 1.0f, 1.0},
    }};
    for (const Case& item : cases)
    {
        CAPTURE(item.screen.width);
        CAPTURE(item.match);
        const CanvasScaler scaler = ScreenSizeScaler(item.match);
        CHECK(std::abs(ComputeCanvasScale(&scaler, item.screen) - item.expected) <= SCALE_TOLERANCE);
    }

    // Canvas Scaler が無い、無効、Constant Pixel Size は 1。
    CHECK(ComputeCanvasScale(nullptr, {2560, 1080}) == 1.0f);
    CanvasScaler disabled = ScreenSizeScaler(0.0f);
    disabled.enabled = false;
    CHECK(ComputeCanvasScale(&disabled, {2560, 1080}) == 1.0f);
    const CanvasScaler constant;
    CHECK(ComputeCanvasScale(&constant, {2560, 1080}) == 1.0f);
    // match は 0〜1 に切る。
    const CanvasScaler above = ScreenSizeScaler(5.0f);
    CHECK(std::abs(ComputeCanvasScale(&above, {2560, 1080}) - 1.0) <= SCALE_TOLERANCE);
    const CanvasScaler below = ScreenSizeScaler(-5.0f);
    CHECK(std::abs(ComputeCanvasScale(&below, {2560, 1080}) - 1.333333) <= SCALE_TOLERANCE);
}

TEST_CASE("ui layout: canvas size is the screen divided by the scale")
{
    UiFixture fixture;
    fixture.SetScreen(2560, 1080);
    const Entity canvas = fixture.MakeCanvas();
    canvas.Add(ScreenSizeScaler(0.0f));
    fixture.Update();
    REQUIRE(canvas.Has<UiLayoutResult>());
    const UiLayoutResult& result = canvas.Read<UiLayoutResult>();
    CheckVector2(result.rect.size, {1920.0f, 810.0f});
    CheckVector2(result.rect.min, {-960.0f, -405.0f});
    CHECK(std::abs(result.scale_factor - 1.333333) <= SCALE_TOLERANCE);
    CHECK(result.canvas == canvas.GetGuid());
}

TEST_CASE("ui layout: invalid reference resolution falls back to one")
{
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float infinity = std::numeric_limits<float>::infinity();
    for (const Vector2& reference : {Vector2{0.0f, 1080.0f}, Vector2{1920.0f, -1.0f}, Vector2{nan, 1080.0f},
                                     Vector2{1920.0f, nan}, Vector2{infinity, 1080.0f}})
    {
        CAPTURE(reference.x);
        CAPTURE(reference.y);
        CanvasScaler scaler = ScreenSizeScaler(0.5f);
        scaler.reference_resolution = reference;
        CHECK(ComputeCanvasScale(&scaler, {1280, 720}) == 1.0f);

        UiFixture fixture;
        fixture.SetScreen(1280, 720);
        const Entity canvas = fixture.MakeCanvas();
        canvas.Add(scaler);
        const Entity child = fixture.MakeRect(canvas);
        fixture.Update();
        const UiLayoutResult& result = child.Read<UiLayoutResult>();
        CHECK(std::isfinite(result.rect.size.x));
        CHECK(std::isfinite(result.rect.min.y));
        CHECK(std::isfinite(result.world._41));
        CHECK(std::isfinite(result.world._42));
        CHECK(result.scale_factor == 1.0f);
    }

    // match が NaN なら 0 として扱う。画面の幅か高さが 0 なら 1。
    const CanvasScaler nan_match = ScreenSizeScaler(nan);
    CHECK(std::abs(ComputeCanvasScale(&nan_match, {2560, 1080}) - 1.333333) <= SCALE_TOLERANCE);
    const CanvasScaler scaler = ScreenSizeScaler(0.5f);
    CHECK(ComputeCanvasScale(&scaler, {0, 1080}) == 1.0f);
    CHECK(ComputeCanvasScale(&scaler, {1920, 0}) == 1.0f);
}

TEST_CASE("ui layout: transform and digest are unchanged")
{
    UiFixture fixture;
    const Entity canvas = fixture.MakeCanvas();
    canvas.Add(ScreenSizeScaler(0.5f));
    const Entity child = fixture.MakeRect(canvas, CenteredRect({10.0f, 20.0f}));
    child.Get<Transform>().local_position = {7.0f, 9.0f, 3.0f};
    const Transform canvas_before = canvas.Read<Transform>();
    const Transform child_before = child.Read<Transform>();
    const auto digest_before = SDEngine::Scene::ComputeSceneDigest(fixture.scene);

    fixture.Update();
    fixture.Update();

    REQUIRE(child.Has<UiLayoutResult>());
    const Transform& canvas_after = canvas.Read<Transform>();
    const Transform& child_after = child.Read<Transform>();
    CHECK(canvas_after.local_position == canvas_before.local_position);
    CHECK(canvas_after.local_rotation == canvas_before.local_rotation);
    CHECK(canvas_after.local_scale == canvas_before.local_scale);
    CHECK(child_after.local_position == child_before.local_position);
    CHECK(child_after.local_rotation == child_before.local_rotation);
    CHECK(child_after.local_scale == child_before.local_scale);
    CHECK(SDEngine::Scene::ComputeSceneDigest(fixture.scene) == digest_before);
}

TEST_CASE("ui layout: nested canvas warns once and joins the outer canvas")
{
    UiWarningCapture warnings;
    UiFixture fixture;
    const Entity outer = fixture.MakeCanvas();
    const Entity first = fixture.MakeRect(outer);
    const Entity inner = fixture.MakeRect(outer);
    inner.Add(Canvas{.sorting_order = 100});
    const Entity inner_child = fixture.MakeRect(inner);
    const Entity last = fixture.MakeRect(outer);

    fixture.Update();
    fixture.Update();

    CHECK(warnings.messages.size() == 1);
    REQUIRE(inner.Has<UiLayoutResult>());
    REQUIRE(inner_child.Has<UiLayoutResult>());
    CHECK(inner.Read<UiLayoutResult>().canvas == outer.GetGuid());
    CHECK(inner_child.Read<UiLayoutResult>().canvas == outer.GetGuid());
    // 内側の Sort Order は使わない。Hierarchy の順のまま。
    CHECK(first.Read<UiLayoutResult>().draw_order < inner.Read<UiLayoutResult>().draw_order);
    CHECK(inner.Read<UiLayoutResult>().draw_order < inner_child.Read<UiLayoutResult>().draw_order);
    CHECK(inner_child.Read<UiLayoutResult>().draw_order < last.Read<UiLayoutResult>().draw_order);
}

TEST_CASE("ui layout: rect transform without canvas is ignored")
{
    UiFixture fixture;
    const Entity root = fixture.Make();
    root.Add(RectTransform{});
    const Entity child = fixture.MakeRect(root);
    fixture.Update();
    CHECK(!root.Has<UiLayoutResult>());
    CHECK(!child.Has<UiLayoutResult>());

    // ほかに Canvas があっても、その外の Rect Transform には付けない。
    const Entity canvas = fixture.MakeCanvas();
    const Entity inside = fixture.MakeRect(canvas);
    fixture.Update();
    CHECK(inside.Has<UiLayoutResult>());
    CHECK(!root.Has<UiLayoutResult>());
    CHECK(!child.Has<UiLayoutResult>());
}

TEST_CASE("ui layout: stale results are removed")
{
    UiFixture fixture;
    const Entity canvas = fixture.MakeCanvas();
    const Entity moved = fixture.MakeRect(canvas);
    const Entity stripped = fixture.MakeRect(canvas);
    const Entity kept = fixture.MakeRect(canvas);
    const Entity outside = fixture.Make();
    fixture.Update();
    REQUIRE(moved.Has<UiLayoutResult>());
    REQUIRE(stripped.Has<UiLayoutResult>());
    REQUIRE(kept.Has<UiLayoutResult>());

    SUBCASE("moved out of the canvas")
    {
        fixture.Attach(moved, outside);
        fixture.Update();
        CHECK(!moved.Has<UiLayoutResult>());
        CHECK(kept.Has<UiLayoutResult>());
    }
    SUBCASE("rect transform removed")
    {
        stripped.Remove<RectTransform>();
        fixture.Update();
        CHECK(!stripped.Has<UiLayoutResult>());
        CHECK(kept.Has<UiLayoutResult>());
    }
    SUBCASE("last canvas removed")
    {
        canvas.Remove<Canvas>();
        fixture.Update();
        CHECK(!canvas.Has<UiLayoutResult>());
        CHECK(!moved.Has<UiLayoutResult>());
        CHECK(!stripped.Has<UiLayoutResult>());
        CHECK(!kept.Has<UiLayoutResult>());
    }
}

TEST_CASE("ui layout: steady frame does not allocate")
{
    UiFixture fixture;
    for (const int32_t sorting_order : {2, 0, 1})
    {
        const Entity holder = fixture.Make();
        const Entity canvas = fixture.MakeCanvas(holder, sorting_order);
        canvas.Add(ScreenSizeScaler(0.5f));
        const Entity panel = fixture.MakeRect(canvas);
        const Entity plain = fixture.Make(panel);
        fixture.MakeRect(plain, CenteredRect({10.0f, 0.0f}));
        const Entity nested = fixture.MakeRect(panel);
        nested.Add(Canvas{});
        fixture.MakeRect(nested);
    }
    const Entity orphan = fixture.Make();
    orphan.Add(RectTransform{});

    for (int frame = 0; frame < 3; ++frame)
    {
        fixture.Update();
    }
    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    fixture.Update();
    CHECK(SDEngine::Tests::GetThreadAllocationCount() - before == 0);
}

TEST_CASE("ui layout: draw order follows sort order then hierarchy")
{
    UiFixture fixture;
    const Entity a = fixture.MakeCanvas(std::nullopt, 1);
    const Entity b = fixture.MakeCanvas(std::nullopt, 0);
    const Entity c = fixture.MakeCanvas(std::nullopt, 0);
    const Entity child_1 = fixture.MakeRect(a);
    const Entity grandchild = fixture.MakeRect(child_1);
    const Entity child_2 = fixture.MakeRect(a);
    fixture.Update();

    const auto order = [](Entity entity) { return entity.Read<UiLayoutResult>().draw_order; };
    CHECK(order(b) < order(c));
    CHECK(order(c) < order(a));
    CHECK(order(a) < order(child_1));
    CHECK(order(child_1) < order(grandchild));
    CHECK(order(grandchild) < order(child_2));
}

TEST_CASE("ui layout: inactive parent or disabled canvas hides the child")
{
    UiFixture fixture;
    fixture.SetScreen(400, 300);
    const Entity a = fixture.Make();
    const Entity b = fixture.Make(a);
    const Entity canvas = fixture.MakeCanvas(b);
    const Entity parent = fixture.MakeRect(canvas, CenteredRect({10.0f, 20.0f}));
    const Entity child = fixture.MakeRect(parent, CenteredRect({5.0f, 0.0f}));
    fixture.Update();
    REQUIRE(child.Has<UiLayoutResult>());
    const UiLayoutResult shown = child.Read<UiLayoutResult>();
    CHECK(shown.visible);

    const auto check_hidden_then_shown = [&](auto&& hide, auto&& show) {
        hide();
        fixture.Update();
        REQUIRE(child.Has<UiLayoutResult>());
        const UiLayoutResult& hidden = child.Read<UiLayoutResult>();
        CHECK(!hidden.visible);
        CHECK(hidden.rect.min == shown.rect.min);
        CHECK(hidden.rect.size == shown.rect.size);
        CHECK(WorldOrigin(child) == Vector3{shown.world._41, shown.world._42, shown.world._43});
        show();
        fixture.Update();
        CHECK(child.Read<UiLayoutResult>().visible);
    };

    for (const Entity target : {a, b, canvas, parent})
    {
        check_hidden_then_shown([&] { target.Get<EntityInfo>().is_active = false; },
                                [&] { target.Get<EntityInfo>().is_active = true; });
    }
    check_hidden_then_shown([&] { canvas.Get<Canvas>().enabled = false; },
                            [&] { canvas.Get<Canvas>().enabled = true; });
}

TEST_CASE("ui layout: rect transform uses only z of the local position")
{
    UiFixture fixture;
    fixture.SetScreen(400, 300);
    const Entity canvas = fixture.MakeCanvas();
    const Entity child = fixture.MakeRect(canvas);
    child.Get<Transform>().local_position = {7.0f, 9.0f, 3.0f};
    fixture.Update();
    REQUIRE(child.Has<UiLayoutResult>());
    CheckVector3(WorldOrigin(child), {200.0f, 150.0f, 3.0f});
}

TEST_CASE("ui layout: root canvas ignores its own transform")
{
    UiFixture fixture;
    fixture.SetScreen(400, 300);
    const Entity canvas = fixture.MakeCanvas();
    Transform& transform = canvas.Get<Transform>();
    transform.local_position = {50.0f, 60.0f, 70.0f};
    transform.local_rotation = QUARTER_TURN_Z;
    transform.local_scale = {2.0f, 2.0f, 2.0f};
    RectTransform canvas_rect;
    canvas_rect.size_delta = {10.0f, 10.0f};
    canvas.Add(canvas_rect);
    const Entity child = fixture.MakeRect(canvas, CenteredRect({10.0f, 0.0f}));
    fixture.Update();
    REQUIRE(canvas.Has<UiLayoutResult>());
    REQUIRE(child.Has<UiLayoutResult>());
    CheckVector2(canvas.Read<UiLayoutResult>().rect.size, {400.0f, 300.0f});
    CheckVector3(WorldOrigin(canvas), {200.0f, 150.0f, 0.0f});
    CheckVector3(WorldOrigin(child), {210.0f, 150.0f, 0.0f});
}

TEST_CASE("ui layout: layout id changes only when the value changes")
{
    UiFixture fixture;
    const Entity canvas = fixture.MakeCanvas();
    const Entity x = fixture.MakeRect(canvas);
    const Entity y = fixture.MakeRect(canvas);
    fixture.Update();
    REQUIRE(x.Has<UiLayoutResult>());
    REQUIRE(y.Has<UiLayoutResult>());
    const uint64_t x_first = x.Read<UiLayoutResult>().layout_id;
    const uint64_t y_first = y.Read<UiLayoutResult>().layout_id;
    CHECK(x_first != 0);
    CHECK(y_first != 0);
    CHECK(x_first != y_first);

    fixture.Update();
    CHECK(x.Read<UiLayoutResult>().layout_id == x_first);
    CHECK(y.Read<UiLayoutResult>().layout_id == y_first);

    x.Get<RectTransform>().anchored_position = {3.0f, 0.0f};
    fixture.Update();
    CHECK(x.Read<UiLayoutResult>().layout_id != x_first);
    CHECK(x.Read<UiLayoutResult>().layout_id != y_first);
    CHECK(y.Read<UiLayoutResult>().layout_id == y_first);
}

TEST_CASE("ui layout: system is registered for presentation and always runs")
{
    const auto desc = SDEngine::Scene::SystemRegistry::Get().Find("UiLayoutSystem");
    REQUIRE(desc.has_value());
    CHECK(desc->get().timing == SDEngine::FrameTiming::Presentation);
    CHECK(desc->get().run_mode == SDEngine::Scene::SystemRunMode::Always);
}

TEST_CASE("ui layout: system runner lays out while stopped")
{
    SDEngine::TaskScheduler scheduler;
    const auto& registry = SDEngine::Scene::SystemRegistry::Get();
    const auto transform_desc = registry.Find("TransformSystem");
    const auto layout_desc = registry.Find("UiLayoutSystem");
    REQUIRE(transform_desc.has_value());
    REQUIRE(layout_desc.has_value());
    const std::array<SDEngine::Scene::SystemDesc, 2> table = {transform_desc->get(), layout_desc->get()};
    const auto schedule = SDEngine::Scene::BuildSchedule(table);
    REQUIRE(schedule.has_value());
    SDEngine::Scene::SystemRunner runner(*schedule);

    UiFixture fixture;
    const Entity canvas = fixture.MakeCanvas();
    const Entity child = fixture.MakeRect(canvas);
    runner.Run(fixture.scene, false);
    REQUIRE(child.Has<UiLayoutResult>());
    CheckVector2(child.Read<UiLayoutResult>().rect.size, {100.0f, 100.0f});
}

TEST_CASE("ui layout: plain entity between rects passes its transform")
{
    UiFixture fixture;
    fixture.SetScreen(400, 300);
    const Entity canvas = fixture.MakeCanvas();
    const Entity plain = fixture.Make(canvas);
    Transform& transform = plain.Get<Transform>();
    transform.local_position = {30.0f, 40.0f, 0.0f};
    transform.local_rotation = QUARTER_TURN_Z;
    transform.local_scale = {2.0f, 2.0f, 2.0f};
    const Entity child = fixture.MakeRect(plain, CenteredRect({10.0f, 0.0f}));
    fixture.Update();
    REQUIRE(child.Has<UiLayoutResult>());
    CheckVector3(WorldOrigin(child), {230.0f, 210.0f, 0.0f});
    CHECK(!plain.Has<UiLayoutResult>());
}

TEST_CASE("ui layout: missing transform and entity info use the defaults")
{
    UiFixture fixture;
    fixture.SetScreen(400, 300);
    const Entity canvas = fixture.Make(std::nullopt, false);
    canvas.Add(Canvas{});
    const Entity plain = fixture.Make(canvas, false);
    const Entity child = fixture.Make(plain, false);
    child.Add(CenteredRect({10.0f, 0.0f}));
    fixture.Update();
    REQUIRE(child.Has<UiLayoutResult>());
    CheckVector3(WorldOrigin(child), {210.0f, 150.0f, 0.0f});
    CHECK(child.Read<UiLayoutResult>().visible);
    CHECK(!canvas.Has<Transform>());
    CHECK(!plain.Has<Transform>());
    CHECK(!child.Has<Transform>());
}

TEST_CASE("ui layout: zero and negative sizes stay finite")
{
    UiFixture fixture;
    const Entity canvas = fixture.MakeCanvas();
    RectTransform rect;
    rect.size_delta = {0.0f, -50.0f};
    const Entity child = fixture.MakeRect(canvas, rect);
    fixture.Update();
    REQUIRE(child.Has<UiLayoutResult>());
    const UiLayoutResult& result = child.Read<UiLayoutResult>();
    CHECK(result.rect.size == Vector2{0.0f, -50.0f});
    CHECK(std::isfinite(result.rect.min.x));
    CHECK(std::isfinite(result.rect.min.y));
}

TEST_CASE("ui layout: ten thousand levels deep does not overflow the stack")
{
    constexpr uint32_t DEPTH = 10000;
    UiFixture fixture;
    // 上から子を足すと、SetParent の輪の検査が毎回根まで上り、Debug で数分かかる。そのため、下から組む。
    const Entity deepest = fixture.Make();
    deepest.Add(RectTransform{});
    Entity top = deepest;
    for (uint32_t level = 1; level < DEPTH; ++level)
    {
        const Entity parent = fixture.Make();
        parent.Add(RectTransform{});
        fixture.Attach(top, parent);
        top = parent;
    }
    const Entity canvas = fixture.MakeCanvas();
    fixture.Attach(top, canvas);
    fixture.Update();
    REQUIRE(deepest.Has<UiLayoutResult>());
    CHECK(deepest.Read<UiLayoutResult>().canvas == canvas.GetGuid());
    CHECK(deepest.Read<UiLayoutResult>().draw_order == DEPTH);
}

TEST_CASE("ui layout: screen size change updates the next layout")
{
    UiFixture fixture;
    fixture.SetScreen(1920, 1080);
    const Entity canvas = fixture.MakeCanvas();
    canvas.Add(ScreenSizeScaler(0.5f));
    const Entity child = fixture.MakeRect(canvas);
    fixture.Update();
    CHECK(std::abs(child.Read<UiLayoutResult>().scale_factor - 1.0) <= SCALE_TOLERANCE);

    fixture.SetScreen(1280, 720);
    fixture.Update();
    CHECK(std::abs(child.Read<UiLayoutResult>().scale_factor - 0.666667) <= SCALE_TOLERANCE);
    CheckVector2(canvas.Read<UiLayoutResult>().rect.size, {1920.0f, 1080.0f});
}

TEST_CASE("ui components: default values and file names round trip")
{
    const RectTransform rect_default;
    CHECK(rect_default.anchor_min == Vector2{0.5f, 0.5f});
    CHECK(rect_default.anchor_max == Vector2{0.5f, 0.5f});
    CHECK(rect_default.anchored_position == Vector2{0.0f, 0.0f});
    CHECK(rect_default.size_delta == Vector2{100.0f, 100.0f});
    CHECK(rect_default.pivot == Vector2{0.5f, 0.5f});
    const Canvas canvas_default;
    CHECK(canvas_default.enabled);
    CHECK(canvas_default.sorting_order == 0);
    const CanvasScaler scaler_default;
    CHECK(scaler_default.enabled);
    CHECK(scaler_default.ui_scale_mode == CanvasScaleMode::ConstantPixelSize);
    CHECK(scaler_default.reference_resolution == Vector2{1920.0f, 1080.0f});
    CHECK(scaler_default.match_width_or_height == 0.0f);

    const auto& components = SDEngine::Scene::ComponentRegistry::Get();
    for (const char* name : {"RectTransform", "Canvas", "CanvasScaler"})
    {
        CAPTURE(name);
        REQUIRE(components.Find(name).has_value());
    }

    SDEngine::Scene::Scene scene;
    const SDEngine::Guid guid = TestGuid(1);
    Entity entity = *scene.CreateEntity(guid);
    entity.Add(EntityInfo{.name = "ui"});
    entity.Add(Transform{});
    RectTransform rect;
    rect.anchor_min = {0.0f, 0.25f};
    rect.anchor_max = {1.0f, 0.75f};
    rect.anchored_position = {12.0f, -34.0f};
    rect.size_delta = {-20.0f, 56.0f};
    rect.pivot = {0.0f, 1.0f};
    entity.Add(rect);
    entity.Add(Canvas{.enabled = false, .sorting_order = -3});
    CanvasScaler scaler = ScreenSizeScaler(0.25f);
    scaler.enabled = false;
    scaler.reference_resolution = {1280.0f, 720.0f};
    entity.Add(scaler);

    const auto text = SDEngine::Scene::WriteSceneYaml(scene);
    REQUIRE(text.has_value());
    CAPTURE(*text);
    for (const char* name : {"--- !u!224 ", "RectTransform:", "m_AnchorMin:", "m_AnchorMax:", "m_AnchoredPosition:",
                             "m_SizeDelta:", "m_Pivot:", "--- !u!223 ", "Canvas:", "m_Enabled:", "m_SortingOrder:",
                             "m_UiScaleMode:", "m_ReferenceResolution:", "m_MatchWidthOrHeight:", "CanvasScaler"})
    {
        CAPTURE(name);
        CHECK(text->find(name) != std::string::npos);
    }

    SDEngine::Scene::Scene loaded;
    const auto result = SDEngine::Scene::LoadSceneYaml(loaded, *text);
    INFO((result.has_value() ? std::string() : result.error().message));
    REQUIRE(result.has_value());
    const auto loaded_entity = loaded.FindEntity(guid);
    REQUIRE(loaded_entity.has_value());
    REQUIRE(loaded_entity->Has<RectTransform>());
    REQUIRE(loaded_entity->Has<Canvas>());
    REQUIRE(loaded_entity->Has<CanvasScaler>());
    const RectTransform& loaded_rect = loaded_entity->Read<RectTransform>();
    CHECK(loaded_rect.anchor_min == rect.anchor_min);
    CHECK(loaded_rect.anchor_max == rect.anchor_max);
    CHECK(loaded_rect.anchored_position == rect.anchored_position);
    CHECK(loaded_rect.size_delta == rect.size_delta);
    CHECK(loaded_rect.pivot == rect.pivot);
    CHECK(!loaded_entity->Read<Canvas>().enabled);
    CHECK(loaded_entity->Read<Canvas>().sorting_order == -3);
    const CanvasScaler& loaded_scaler = loaded_entity->Read<CanvasScaler>();
    CHECK(!loaded_scaler.enabled);
    CHECK(loaded_scaler.ui_scale_mode == CanvasScaleMode::ScaleWithScreenSize);
    CHECK(loaded_scaler.reference_resolution == scaler.reference_resolution);
    CHECK(loaded_scaler.match_width_or_height == 0.25f);
    CHECK(*SDEngine::Scene::WriteSceneYaml(loaded) == *text);
}
