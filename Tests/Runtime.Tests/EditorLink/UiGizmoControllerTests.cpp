#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>

#include <doctest/doctest.h>
#include <imgui.h>

#include "Core/Input.h"
#include "EditorLink/GizmoController.h"
#include "EditorLink/Picking.h"
#include "EditorLink/Protocol/Messages.h"
#include "EditorLink/UiHandles.h"
#include "EditorLink/UiPicking.h"
#include "EditorLink/UiSceneFixture.h"
#include "Scene/TransformSystem.h"

// Scene View の UI のつまみ。入力は、本番（SceneViewTools）と同じ順で、ギズモとクリック選択に渡す。
// 期待値は、共通の準備（UiSceneFixture.h）から手で求めた。
namespace
{
    using SDEngine::Float2;
    using SDEngine::Guid;
    using SDEngine::InputEvent;
    using SDEngine::InputEventType;
    using SDEngine::MouseButton;
    using SDEngine::Vector2;
    using SDEngine::EditorLink::Envelope;
    using SDEngine::EditorLink::GizmoBegin;
    using SDEngine::EditorLink::GizmoCancel;
    using SDEngine::EditorLink::GizmoController;
    using SDEngine::EditorLink::GizmoEnd;
    using SDEngine::EditorLink::GizmoTool;
    using SDEngine::EditorLink::Picked;
    using SDEngine::EditorLink::Picking;
    using SDEngine::EditorLink::ReadMessage;
    using SDEngine::Scene::Entity;
    using SDEngine::Scene::RectTransform;
    using SDEngine::Tests::MakeUiBoardCamera;
    using SDEngine::Tests::UI_VIEW_SIZE;
    using SDEngine::Tests::UiSceneFixture;

    constexpr float TOLERANCE = 0.01f;
    constexpr int32_t KEY_ESCAPE = 0x1B;

    // 描画なしの ImGui の文脈、ギズモ、クリック選択。
    struct UiGizmoFixture
    {
        UiGizmoFixture()
            : context(ImGui::CreateContext()),
              gizmo([this](const Envelope& envelope) { this->sent.push_back(envelope); },
                    [this]() -> SDEngine::Scene::Scene& { return this->ui.scene; }),
              picking([this](const Envelope& envelope) { this->sent.push_back(envelope); },
                      [](uint64_t, uint32_t) -> std::optional<Guid> { return std::nullopt; },
                      [this](int32_t x, int32_t y) {
                          return SDEngine::EditorLink::PickUi(this->ui.scene, this->camera, UI_VIEW_SIZE, UI_VIEW_SIZE,
                                                              static_cast<float>(x), static_cast<float>(y));
                      })
        {
            ImGui::SetCurrentContext(this->context);
            ImGuiIO& io = ImGui::GetIO();
            io.IniFilename = nullptr;
            io.LogFilename = nullptr;
            io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
            io.Fonts->AddFontDefault();
            io.DisplaySize = ImVec2(static_cast<float>(UI_VIEW_SIZE), static_cast<float>(UI_VIEW_SIZE));
            this->canvas = this->ui.MakeCanvas();
            this->element = this->ui.MakeImage(*this->canvas);
            this->ui.Update();
            this->gizmo.SetTool(GizmoTool::Move, {}, {});
            this->Select({this->element->GetGuid()});
        }

        ~UiGizmoFixture()
        {
            // ImGuizmo の状態はプロセスで 1 つなので、次のテストに押したままのボタンを残さない。
            this->gizmo.HandleInput({.type = InputEventType::Reset});
            this->Frame();
            this->Frame();
            ImGui::SetCurrentContext(this->context);
            ImGui::DestroyContext(this->context);
            ImGui::SetCurrentContext(nullptr);
        }

        UiGizmoFixture(const UiGizmoFixture&) = delete;
        UiGizmoFixture& operator=(const UiGizmoFixture&) = delete;

        void Select(const std::vector<Guid>& guids)
        {
            this->gizmo.SetSelection(guids, guids.empty() ? std::nullopt : std::optional<Guid>(guids.front()));
        }

        // 入力 1 件を、本番と同じ順で渡す。
        void Input(const InputEvent& event)
        {
            const bool consumed = this->gizmo.ConsumesForPicking(event, this->camera, UI_VIEW_SIZE, UI_VIEW_SIZE);
            this->gizmo.HandleInput(event);
            if (!consumed)
            {
                this->picking.HandleInput(event);
            }
        }

        void Press(const Float2& point)
        {
            this->Input({.type = InputEventType::MouseDown, .button = MouseButton::Left, .x = point.x, .y = point.y});
        }

        void MoveTo(const Float2& point)
        {
            this->Input({.type = InputEventType::MouseMove, .x = point.x, .y = point.y});
        }

        void Release(const Float2& point)
        {
            this->Input({.type = InputEventType::MouseUp, .button = MouseButton::Left, .x = point.x, .y = point.y});
        }

        void Frame()
        {
            ImGui::SetCurrentContext(this->context);
            // World Space の Canvas の配置は LocalToWorld を読む。
            SDEngine::Scene::UpdateTransforms(this->ui.scene);
            this->ui.Update();
            ImGui::GetIO().DeltaTime = 1.0f / 60.0f;
            this->gizmo.BeforeFrame(UI_VIEW_SIZE, UI_VIEW_SIZE);
            ImGui::NewFrame();
            this->gizmo.DrawGizmo(this->camera, UI_VIEW_SIZE, UI_VIEW_SIZE);
            ImGui::EndFrame();
        }

        template <typename T> std::vector<T> Sent() const
        {
            std::vector<T> result;
            for (const Envelope& envelope : this->sent)
            {
                if (envelope.type == T::TYPE_NAME)
                {
                    result.push_back(*ReadMessage<T>(envelope));
                }
            }
            return result;
        }

        [[nodiscard]] const RectTransform& Rect() const
        {
            return this->element->Read<RectTransform>();
        }

        ImGuiContext* context;
        UiSceneFixture ui;
        std::vector<Envelope> sent;
        SDEngine::RenderPipeline::Camera camera = MakeUiBoardCamera();
        GizmoController gizmo;
        Picking picking;
        std::optional<Entity> canvas;
        std::optional<Entity> element;
    };

    void CheckVector2(const Vector2& actual, const Vector2& expected)
    {
        CHECK(std::abs(actual.x - expected.x) <= TOLERANCE);
        CHECK(std::abs(actual.y - expected.y) <= TOLERANCE);
    }
}

TEST_CASE("ui: move tool sends rects and no entities")
{
    UiGizmoFixture fixture;
    fixture.Frame();

    fixture.Press({500, 400});
    fixture.Frame();
    fixture.MoveTo({540, 400});
    fixture.Frame();
    fixture.Release({540, 400});
    fixture.Frame();

    const auto begins = fixture.Sent<GizmoBegin>();
    REQUIRE(begins.size() == 1);
    CHECK(begins[0].tool == GizmoTool::Move);
    CHECK(begins[0].entities.empty());
    REQUIRE(begins[0].rects.size() == 1);
    CHECK(begins[0].rects[0].guid == fixture.element->GetGuid().ToString());
    CheckVector2(begins[0].rects[0].size_delta, {200, 100});
    CheckVector2(begins[0].rects[0].anchored_position, {0, 0});
    const auto ends = fixture.Sent<GizmoEnd>();
    REQUIRE(ends.size() == 1);
    CHECK(ends[0].session == begins[0].session);
    CHECK(ends[0].entities.empty());
    REQUIRE(ends[0].rects.size() == 1);
    CheckVector2(ends[0].rects[0].size_delta, {240, 100});
    CheckVector2(ends[0].rects[0].anchored_position, {20, 0});
    CheckVector2(ends[0].rects[0].anchor_min, {0.5f, 0.5f});
    CheckVector2(ends[0].rects[0].anchor_max, {0.5f, 0.5f});
    CheckVector2(fixture.Rect().size_delta, {240, 100});
    CHECK_FALSE(fixture.gizmo.IsDragging());
    CHECK(fixture.Sent<Picked>().empty());
}

TEST_CASE("ui: small movement inside is a click")
{
    UiGizmoFixture fixture;
    fixture.Frame();

    fixture.Press({450, 420});
    fixture.Frame();
    fixture.MoveTo({453, 420});
    fixture.Frame();
    fixture.Release({453, 420});
    fixture.Frame();

    CHECK(fixture.Sent<GizmoBegin>().empty());
    REQUIRE(fixture.Sent<Picked>().size() == 1);
    CHECK(fixture.Sent<Picked>()[0].guid == fixture.element->GetGuid().ToString());
    CheckVector2(fixture.Rect().anchored_position, {0, 0});
}

TEST_CASE("ui: drag that returns is not a click")
{
    UiGizmoFixture fixture;
    fixture.Frame();

    fixture.Press({450, 420});
    fixture.MoveTo({470, 420});
    fixture.Frame();
    fixture.MoveTo({451, 420});
    fixture.Release({451, 420});
    fixture.Frame();

    CHECK(fixture.Sent<GizmoBegin>().size() == 1);
    CHECK(fixture.Sent<GizmoEnd>().size() == 1);
    CHECK(fixture.Sent<Picked>().empty());
    CheckVector2(fixture.Rect().anchored_position, {1, 0});
}

TEST_CASE("ui: drag inside one frame sends begin and end")
{
    UiGizmoFixture fixture;
    fixture.Frame();

    fixture.Press({500, 400});
    fixture.Release({540, 400});
    fixture.Frame();

    CHECK(fixture.Sent<GizmoBegin>().size() == 1);
    const auto ends = fixture.Sent<GizmoEnd>();
    REQUIRE(ends.size() == 1);
    REQUIRE(ends[0].rects.size() == 1);
    CHECK(std::abs(ends[0].rects[0].size_delta.x - 240.0f) <= TOLERANCE);
}

TEST_CASE("ui: move after release keeps the released value")
{
    UiGizmoFixture fixture;
    fixture.Frame();

    fixture.Press({500, 400});
    fixture.Release({540, 400});
    fixture.MoveTo({600, 400});
    fixture.Frame();

    const auto ends = fixture.Sent<GizmoEnd>();
    REQUIRE(ends.size() == 1);
    REQUIRE(ends[0].rects.size() == 1);
    CheckVector2(ends[0].rects[0].size_delta, {240, 100});
    CheckVector2(ends[0].rects[0].anchored_position, {20, 0});
    CheckVector2(fixture.Rect().size_delta, {240, 100});
    CheckVector2(fixture.Rect().anchored_position, {20, 0});
}

TEST_CASE("ui: press before the release is sent is dropped")
{
    UiGizmoFixture fixture;
    fixture.Frame();

    fixture.Press({500, 400});
    fixture.Release({540, 400});
    fixture.Press({450, 420});
    fixture.Frame();
    fixture.Release({450, 420});
    fixture.Frame();

    CHECK(fixture.Sent<GizmoBegin>().size() == 1);
    CHECK(fixture.Sent<GizmoEnd>().size() == 1);
    CHECK(std::abs(fixture.Rect().size_delta.x - 240.0f) <= TOLERANCE);
    CHECK(fixture.Sent<Picked>().empty());

    // 捨てるのは、その 1 回の押しだけ。次のクリックは選択になる。
    fixture.Press({450, 420});
    fixture.Release({450, 420});
    fixture.Frame();
    CHECK(fixture.Sent<Picked>().size() == 1);
    CHECK(fixture.Sent<GizmoBegin>().size() == 1);
}

TEST_CASE("ui: tool change while pressed inside stops the drag")
{
    UiGizmoFixture fixture;
    fixture.Frame();

    fixture.Press({450, 420});
    fixture.gizmo.SetTool(GizmoTool::Hand, {}, {});
    fixture.gizmo.SetTool(GizmoTool::Move, {}, {});
    fixture.MoveTo({490, 420});
    fixture.Release({490, 420});
    fixture.Frame();

    CHECK(fixture.Sent<GizmoBegin>().empty());
    CHECK(fixture.Sent<GizmoCancel>().empty());
    CheckVector2(fixture.Rect().anchored_position, {0, 0});
    CHECK(fixture.Sent<Picked>().empty());
}

TEST_CASE("ui: selection change while pressed inside stops the drag")
{
    UiGizmoFixture fixture;
    fixture.Frame();

    fixture.Press({450, 420});
    fixture.Select({});
    fixture.Select({fixture.element->GetGuid()});
    fixture.MoveTo({490, 420});
    fixture.Release({490, 420});
    fixture.Frame();

    CHECK(fixture.Sent<GizmoBegin>().empty());
    CHECK(fixture.Sent<GizmoCancel>().empty());
    CheckVector2(fixture.Rect().anchored_position, {0, 0});
    CHECK(fixture.Sent<Picked>().empty());
}

TEST_CASE("ui: edge press is not a click")
{
    UiGizmoFixture fixture;
    fixture.Frame();

    fixture.Press({500, 400});
    fixture.Frame();
    fixture.Release({500, 400});
    fixture.Frame();

    CHECK(fixture.Sent<Picked>().empty());
    CheckVector2(fixture.Rect().size_delta, {200, 100});
}

TEST_CASE("ui: escape restores the start value")
{
    UiGizmoFixture fixture;
    fixture.Frame();

    fixture.Press({500, 400});
    fixture.MoveTo({540, 400});
    fixture.Frame();
    REQUIRE(fixture.Sent<GizmoBegin>().size() == 1);
    REQUIRE(std::abs(fixture.Rect().size_delta.x - 240.0f) <= TOLERANCE);
    fixture.Input({.type = InputEventType::KeyDown, .key = KEY_ESCAPE});
    fixture.Frame();

    const auto cancels = fixture.Sent<GizmoCancel>();
    REQUIRE(cancels.size() == 1);
    CHECK(cancels[0].session == fixture.Sent<GizmoBegin>()[0].session);
    CheckVector2(fixture.Rect().size_delta, {200, 100});
    CheckVector2(fixture.Rect().anchored_position, {0, 0});
    CHECK_FALSE(fixture.gizmo.IsDragging());

    fixture.Release({540, 400});
    fixture.Frame();
    CHECK(fixture.Sent<Picked>().empty());
    CHECK(fixture.Sent<GizmoEnd>().empty());
}

TEST_CASE("ui: query gizmo is hidden while the handles are shown")
{
    UiGizmoFixture fixture;
    fixture.Frame();

    CHECK_FALSE(fixture.gizmo.GetScreenPoints(fixture.camera, UI_VIEW_SIZE, UI_VIEW_SIZE).visible);

    fixture.gizmo.SetTool(GizmoTool::Rotate, {}, {});
    fixture.Frame();
    const auto points = fixture.gizmo.GetScreenPoints(fixture.camera, UI_VIEW_SIZE, UI_VIEW_SIZE);
    REQUIRE(points.visible);
    CHECK(std::abs(points.center.x - 400.0f) <= TOLERANCE);
    CHECK(std::abs(points.center.y - 400.0f) <= TOLERANCE);
}

TEST_CASE("ui: root canvas and multiple selection have no handles")
{
    UiGizmoFixture fixture;
    const Entity second = fixture.ui.MakeImage(*fixture.canvas);
    fixture.Frame();
    const auto drag_right_edge = [&fixture]() {
        fixture.Press({500, 400});
        fixture.MoveTo({540, 400});
        fixture.Frame();
        fixture.Release({540, 400});
        fixture.Frame();
    };

    SUBCASE("root canvas")
    {
        fixture.Select({fixture.canvas->GetGuid()});
        // 板の右の辺と、板の中。
        fixture.Press({800, 400});
        fixture.MoveTo({760, 400});
        fixture.Frame();
        fixture.Release({760, 400});
        fixture.Frame();
        drag_right_edge();
        for (const GizmoTool tool : {GizmoTool::Move, GizmoTool::Rotate, GizmoTool::Scale})
        {
            fixture.gizmo.SetTool(tool, {}, {});
            fixture.Frame();
            CHECK_FALSE(fixture.gizmo.GetScreenPoints(fixture.camera, UI_VIEW_SIZE, UI_VIEW_SIZE).visible);
        }
    }
    SUBCASE("two elements")
    {
        fixture.Select({fixture.element->GetGuid(), second.GetGuid()});
        drag_right_edge();
        for (const GizmoTool tool : {GizmoTool::Move, GizmoTool::Rotate, GizmoTool::Scale})
        {
            fixture.gizmo.SetTool(tool, {}, {});
            fixture.Frame();
            CHECK_FALSE(fixture.gizmo.GetScreenPoints(fixture.camera, UI_VIEW_SIZE, UI_VIEW_SIZE).visible);
        }
    }

    CHECK(fixture.Sent<GizmoBegin>().empty());
    CheckVector2(fixture.Rect().size_delta, {200, 100});
}

namespace
{
    using SDEngine::Matrix4x4;
    using SDEngine::Quaternion;
    using SDEngine::Vector3;
    using SDEngine::EditorLink::GizmoDrag;
    using SDEngine::EditorLink::GizmoPivot;
    using SDEngine::EditorLink::GizmoSpace;
    using SDEngine::EditorLink::GizmoTargets;
    using SDEngine::Scene::Transform;

    constexpr float VALUE_TOLERANCE = 1e-4f;

    [[nodiscard]] Quaternion AroundAxis(int32_t axis, float degrees)
    {
        const float half = degrees * 3.14159265f / 360.0f;
        Quaternion result{0.0f, 0.0f, 0.0f, std::cos(half)};
        (axis == 0 ? result.x : axis == 1 ? result.y : result.z) = std::sin(half);
        return result;
    }

    // マウスの丸めを入れないために、ImGuizmo を通さず、ギズモの変化（change）を直接渡す。
    // Local は、ギズモの軸の上の変化。Global は、ワールドの軸の上の変化で、ギズモの位置は変えない。
    [[nodiscard]] Transform DragDirectly(SDEngine::Scene::Scene& scene, const Entity& entity, GizmoTool tool,
                                         GizmoSpace space, const Matrix4x4& change)
    {
        const std::vector<Guid> selection{entity.GetGuid()};
        GizmoTargets target_set;
        REQUIRE(target_set.CollectTargets(scene, selection));
        bool selection_dirty = true;
        const Matrix4x4 start = target_set.ComputeGizmoMatrix(scene, selection, entity.GetGuid(), GizmoPivot::Pivot,
                                                              space == GizmoSpace::Local, selection_dirty, {});
        GizmoDrag drag;
        drag.BeginDrag(scene, target_set.targets, start, tool, space, {});
        if (space == GizmoSpace::Local)
        {
            drag.gizmo_current = SDEngine::Multiply(change, start);
        }
        else
        {
            Matrix4x4 linear = start;
            linear.m[3][0] = linear.m[3][1] = linear.m[3][2] = 0.0f;
            drag.gizmo_current = SDEngine::Multiply(linear, change);
            for (int32_t column = 0; column < 3; ++column)
            {
                drag.gizmo_current.m[3][column] = start.m[3][column];
            }
        }
        drag.ApplyDrag(scene, target_set.targets, tool);
        return entity.Read<Transform>();
    }

    void CheckVector3(const Vector3& actual, const Vector3& expected)
    {
        CHECK(std::abs(actual.x - expected.x) <= VALUE_TOLERANCE);
        CHECK(std::abs(actual.y - expected.y) <= VALUE_TOLERANCE);
        CHECK(std::abs(actual.z - expected.z) <= VALUE_TOLERANCE);
    }

    void CheckQuaternion(const Quaternion& actual, const Quaternion& expected)
    {
        CHECK(std::abs(actual.x - expected.x) <= VALUE_TOLERANCE);
        CHECK(std::abs(actual.y - expected.y) <= VALUE_TOLERANCE);
        CHECK(std::abs(actual.z - expected.z) <= VALUE_TOLERANCE);
        CHECK(std::abs(actual.w - expected.w) <= VALUE_TOLERANCE);
    }
}

TEST_CASE("ui: rotate keeps the local position")
{
    // 輪がカメラに真正面を向くと、輪の手前の半分の判定が誤差で外れる。そのため、X の周りに 20 度傾ける。
    const double tilt = 20.0 * 3.14159265358979 / 180.0;
    UiGizmoFixture fixture;
    fixture.element->Get<Transform>().local_rotation = AroundAxis(0, 20.0f);
    fixture.gizmo.SetTool(GizmoTool::Rotate, GizmoPivot::Pivot, GizmoSpace::Local);
    fixture.Frame();

    // Z の輪は、要素の X と Y の軸が張る平面の上の、半径がギズモの大きさの 1.2 倍の円。
    const double ring =
        1.2 * GizmoController::ComputeScreenFactor(fixture.camera, UI_VIEW_SIZE, UI_VIEW_SIZE, {400.0f, 400.0f, 0.0f});
    // カメラに近い半分（要素の Y が負の側）の点を、共通の準備のカメラで画面に写す。
    const auto point_on_ring = [&](double degrees) {
        const double radians = degrees * 3.14159265358979 / 180.0;
        const double x = ring * std::cos(radians);
        const double y = ring * std::sin(radians) * std::cos(tilt);
        const double depth = 400.0 + ring * std::sin(radians) * std::sin(tilt);
        return Float2{static_cast<float>(std::round(400.0 + x * 400.0 / depth)),
                      static_cast<float>(std::round(400.0 - y * 400.0 / depth))};
    };
    const Float2 from = point_on_ring(-70.0);
    const Float2 to = point_on_ring(-30.0);
    fixture.MoveTo(from);
    fixture.Frame();
    fixture.Press(from);
    fixture.Frame();
    for (int32_t step = 1; step <= 4; ++step)
    {
        const float t = static_cast<float>(step) / 4.0f;
        fixture.MoveTo({from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * t});
        fixture.Frame();
    }
    fixture.Release(to);
    fixture.Frame();
    fixture.Frame();

    const auto ends = fixture.Sent<GizmoEnd>();
    REQUIRE(ends.size() == 1);
    REQUIRE(ends[0].entities.size() == 1);
    CHECK(ends[0].rects.empty());
    const Transform& transform = fixture.element->Read<Transform>();
    CHECK(std::abs(transform.local_rotation.z) > 0.1f);
    CHECK(transform.local_position == Vector3{0.0f, 0.0f, 0.0f});
    CHECK(ends[0].entities[0].local_position == Vector3{0.0f, 0.0f, 0.0f});
}

TEST_CASE("ui: rotate under a tilted parent")
{
    UiSceneFixture ui;
    const Entity canvas = ui.MakeCanvasWithScaleTwo();
    const Entity parent =
        ui.MakeRect(canvas, SDEngine::Tests::MakeCenteredRect(), {.local_rotation = AroundAxis(0, 60.0f)});
    const Entity element = ui.MakeImage(parent);
    ui.Update();
    const Matrix4x4 change =
        SDEngine::MakeRotation(SDEngine::Float4{0.0f, 0.0f, AroundAxis(2, 30.0f).z, AroundAxis(2, 30.0f).w});

    SUBCASE("local")
    {
        const Transform result = DragDirectly(ui.scene, element, GizmoTool::Rotate, GizmoSpace::Local, change);
        CheckQuaternion(result.local_rotation, {0.0f, 0.0f, 0.258819f, 0.965926f});
        CheckVector3(result.local_scale, {1.0f, 1.0f, 1.0f});
        CheckVector3(result.local_position, {0.0f, 0.0f, 0.0f});
    }
    SUBCASE("global")
    {
        const Transform result = DragDirectly(ui.scene, element, GizmoTool::Rotate, GizmoSpace::Global, change);
        CheckQuaternion(result.local_rotation, {0.0f, 0.224144f, 0.129410f, 0.965926f});
        CheckVector3(result.local_scale, {1.0f, 1.0f, 1.0f});
        CheckVector3(result.local_position, {0.0f, 0.0f, 0.0f});
    }
}

TEST_CASE("ui: scale under a canvas scale of two")
{
    UiSceneFixture ui;
    const Entity canvas = ui.MakeCanvasWithScaleTwo();
    const Entity parent =
        ui.MakeRect(canvas, SDEngine::Tests::MakeCenteredRect(), {.local_rotation = AroundAxis(2, 30.0f)});
    const Entity element =
        ui.MakeImage(parent, SDEngine::Tests::MakeCenteredRect(), {.local_scale = {2.0f, 1.0f, 1.0f}});
    ui.Update();

    const Transform result =
        DragDirectly(ui.scene, element, GizmoTool::Scale, GizmoSpace::Local, SDEngine::MakeScaling({1.5f, 1.0f, 1.0f}));
    CheckVector3(result.local_scale, {3.0f, 1.0f, 1.0f});
    CheckQuaternion(result.local_rotation, {0.0f, 0.0f, 0.0f, 1.0f});
}

TEST_CASE("ui: scale under the root canvas")
{
    UiSceneFixture ui;
    const Entity canvas = ui.MakeCanvasWithScaleTwo();
    const Entity element =
        ui.MakeImage(canvas, SDEngine::Tests::MakeCenteredRect(), {.local_scale = {2.0f, 1.0f, 1.0f}});
    ui.Update();

    const Transform result =
        DragDirectly(ui.scene, element, GizmoTool::Scale, GizmoSpace::Local, SDEngine::MakeScaling({1.5f, 1.0f, 1.0f}));
    CheckVector3(result.local_scale, {3.0f, 1.0f, 1.0f});
    CheckQuaternion(result.local_rotation, {0.0f, 0.0f, 0.0f, 1.0f});
}

TEST_CASE("ui: scale under a plain entity")
{
    UiSceneFixture ui;
    const Entity canvas = ui.MakeCanvasWithScaleTwo();
    const Entity plain = ui.Make(canvas, {.local_rotation = AroundAxis(2, 90.0f), .local_scale = {2.0f, 2.0f, 2.0f}});
    const Entity element = ui.MakeImage(plain);
    ui.Update();

    const Transform result =
        DragDirectly(ui.scene, element, GizmoTool::Scale, GizmoSpace::Local, SDEngine::MakeScaling({1.5f, 1.0f, 1.0f}));
    CheckVector3(result.local_scale, {1.5f, 1.0f, 1.0f});
    CheckQuaternion(result.local_rotation, {0.0f, 0.0f, 0.0f, 1.0f});
}

TEST_CASE("ui: gizmo sits at the pivot on the board")
{
    UiGizmoFixture fixture;
    RectTransform& rect = fixture.element->Get<RectTransform>();
    rect.pivot = {0.0f, 0.5f};
    rect.anchored_position = {-100.0f, 0.0f};
    fixture.element->Get<Transform>().local_position.z = 50.0f;

    for (const GizmoPivot pivot : {GizmoPivot::Pivot, GizmoPivot::Center})
    {
        fixture.gizmo.SetTool(GizmoTool::Rotate, pivot, GizmoSpace::Global);
        fixture.Frame();
        const auto points = fixture.gizmo.GetScreenPoints(fixture.camera, UI_VIEW_SIZE, UI_VIEW_SIZE);
        REQUIRE(points.visible);
        CHECK(std::abs(points.center.x - 300.0f) <= TOLERANCE);
        CHECK(std::abs(points.center.y - 400.0f) <= TOLERANCE);
    }
}

TEST_CASE("ui: entity removed during the drag")
{
    UiGizmoFixture fixture;
    fixture.Frame();

    fixture.Press({500, 400});
    fixture.MoveTo({520, 400});
    fixture.Frame();
    REQUIRE(fixture.Sent<GizmoBegin>().size() == 1);
    fixture.ui.scene.DestroyEntity(*fixture.element);
    fixture.MoveTo({540, 400});
    fixture.Frame();
    fixture.Release({540, 400});
    fixture.Frame();

    CHECK(fixture.Sent<GizmoCancel>().size() == 1);
    CHECK(fixture.Sent<GizmoEnd>().empty());
    CHECK_FALSE(fixture.gizmo.IsDragging());
}

TEST_CASE("ui: parent without layout hides the anchors")
{
    // Canvas と要素のあいだに、Rect Transform の無いエンティティを置く。要素は、画面の中央に出る。
    UiGizmoFixture fixture;
    const Entity plain = fixture.ui.Make(*fixture.canvas);
    const Entity element = fixture.ui.MakeImage(plain);
    fixture.Select({element.GetGuid()});
    fixture.Frame();

    SUBCASE("anchor positions do not move the anchors")
    {
        // 中心の印と、右上の印が出るはずの位置。
        for (const Float2 point : {Float2{400, 400}, Float2{412, 388}})
        {
            fixture.Press(point);
            fixture.MoveTo({point.x + 80.0f, point.y});
            fixture.Frame();
            fixture.Release({point.x + 80.0f, point.y});
            fixture.Frame();
            fixture.Press({point.x + 80.0f, point.y});
            fixture.MoveTo(point);
            fixture.Frame();
            fixture.Release(point);
            fixture.Frame();
        }
        CheckVector2(element.Read<RectTransform>().anchor_min, {0.5f, 0.5f});
        CheckVector2(element.Read<RectTransform>().anchor_max, {0.5f, 0.5f});
    }
    SUBCASE("the right edge still moves")
    {
        fixture.Press({500, 400});
        fixture.MoveTo({540, 400});
        fixture.Frame();
        fixture.Release({540, 400});
        fixture.Frame();
        CheckVector2(element.Read<RectTransform>().size_delta, {240, 100});
    }
}

TEST_CASE("ui: layout child keeps its driven values")
{
    struct DragCase
    {
        const char* name;
        Float2 from;
        Float2 to;
        bool is_started;
    };
    const DragCase cases[] = {
        {"top edge", {400, 200}, {400, 170}, true},
        {"top right corner", {600, 200}, {640, 170}, true},
        {"inside", {400, 250}, {440, 220}, false},
        {"right edge", {600, 250}, {640, 250}, false},
    };
    for (const DragCase& item : cases)
    {
        CAPTURE(item.name);
        UiGizmoFixture fixture;
        const SDEngine::Tests::UiLayoutChild pair = SDEngine::Tests::MakeUiLayoutChild(fixture.ui, *fixture.canvas);
        fixture.element = pair.child;
        fixture.Select({pair.child.GetGuid()});
        fixture.Frame();

        fixture.Press(item.from);
        fixture.Frame();
        fixture.MoveTo(item.to);
        fixture.Frame();
        fixture.Release(item.to);
        fixture.Frame();

        const auto ends = fixture.Sent<GizmoEnd>();
        if (!item.is_started)
        {
            CHECK(fixture.Sent<GizmoBegin>().empty());
            CHECK(ends.empty());
            CheckVector2(fixture.Rect().size_delta, {200, 100});
            CheckVector2(fixture.Rect().anchored_position, {7, 9});
            continue;
        }
        CHECK(fixture.Sent<GizmoBegin>().size() == 1);
        REQUIRE(ends.size() == 1);
        REQUIRE(ends[0].rects.size() == 1);
        // 高さだけが変わる。部品が決める位置と幅は、保存した値のまま。
        CheckVector2(ends[0].rects[0].size_delta, {200, 130});
        CheckVector2(ends[0].rects[0].anchored_position, {7, 9});
        CheckVector2(ends[0].rects[0].anchor_min, {0.5f, 0.5f});
        CheckVector2(ends[0].rects[0].anchor_max, {0.5f, 0.5f});
        CheckVector2(fixture.Rect().size_delta, {200, 130});
        CheckVector2(fixture.Rect().anchored_position, {7, 9});
    }
}

// World Space の Canvas の下の UI。つまみ、枠、ドラッグは、Canvas の実際の位置で働く。
namespace
{
    struct WorldSetup
    {
        Entity canvas;
        Entity element;
    };

    // 準備 S。カメラは原点から +Z を向く。Canvas は 400 x 200、位置 (0, 0, 4)、Y に 60 度、拡大 0.02。
    // 要素は 100 x 50 で、Canvas の中心から横に position.x。
    // 画面の (x, 400) の、Canvas の中心からの横の位置は 4r / (0.5 + 0.8660254r) / 0.02、r = (x - 400) / 400。
    // x = 500 は 69.783、x = 560 は 94.517、x = 576 は 99.881。Canvas の Y 軸は画面の縦と平行。
    WorldSetup MakeWorldSetup(UiGizmoFixture& fixture, Vector2 position = {50.0f, 0.0f},
                              const SDEngine::Scene::Transform& element_transform = {})
    {
        Entity canvas = fixture.ui.Make(std::nullopt, {.local_position = {0.0f, 0.0f, 4.0f},
                                                       .local_rotation = {0.0f, 0.5f, 0.0f, 0.8660254f},
                                                       .local_scale = {0.02f, 0.02f, 0.02f}});
        canvas.Add(RectTransform{.size_delta = {400.0f, 200.0f}});
        canvas.Add(SDEngine::Scene::Canvas{.render_mode = SDEngine::Scene::CanvasRenderMode::WorldSpace});
        const Entity element = fixture.ui.MakeImage(
            canvas, RectTransform{.anchored_position = position, .size_delta = {100.0f, 50.0f}}, element_transform);
        fixture.camera = SDEngine::RenderPipeline::Camera{};
        fixture.camera.fov_y = 1.57079633f;
        fixture.Select({element.GetGuid()});
        return {canvas, element};
    }

    void DragWorld(UiGizmoFixture& fixture, const Float2& from, const Float2& to)
    {
        fixture.Frame();
        fixture.Press(from);
        fixture.Frame();
        fixture.MoveTo(to);
        fixture.Frame();
        fixture.Release(to);
        fixture.Frame();
    }
}

TEST_CASE("ui: world right edge")
{
    UiGizmoFixture fixture;
    const WorldSetup world = MakeWorldSetup(fixture);

    // 横の位置の差は 69.783 - 99.881 = -30.098。
    DragWorld(fixture, {576, 400}, {500, 400});

    const auto begins = fixture.Sent<GizmoBegin>();
    REQUIRE(begins.size() == 1);
    CHECK(begins[0].entities.empty());
    REQUIRE(begins[0].rects.size() == 1);
    const auto ends = fixture.Sent<GizmoEnd>();
    REQUIRE(ends.size() == 1);
    REQUIRE(ends[0].rects.size() == 1);
    CheckVector2(ends[0].rects[0].size_delta, {69.902f, 50.0f});
    CheckVector2(ends[0].rects[0].anchored_position, {34.951f, 0.0f});
    CheckVector2(world.element.Read<RectTransform>().size_delta, {69.902f, 50.0f});
    CheckVector2(world.element.Read<RectTransform>().anchored_position, {34.951f, 0.0f});
}

TEST_CASE("ui: world left edge")
{
    UiGizmoFixture fixture;
    const WorldSetup world = MakeWorldSetup(fixture);

    // 押す点は、アンカーの中心の印 (400, 400) から 20 px 離れている。横の位置の差は +69.783。
    DragWorld(fixture, {400, 380}, {500, 380});

    const auto ends = fixture.Sent<GizmoEnd>();
    REQUIRE(ends.size() == 1);
    REQUIRE(ends[0].rects.size() == 1);
    CheckVector2(ends[0].rects[0].size_delta, {30.217f, 50.0f});
    CheckVector2(ends[0].rects[0].anchored_position, {84.892f, 0.0f});
    const RectTransform& rect = world.element.Read<RectTransform>();
    CheckVector2(rect.size_delta, {30.217f, 50.0f});
    CheckVector2(rect.anchored_position, {84.892f, 0.0f});
    CheckVector2(rect.anchor_min, {0.5f, 0.5f});
    CheckVector2(rect.anchor_max, {0.5f, 0.5f});
}

TEST_CASE("ui: world inside")
{
    UiGizmoFixture fixture;
    const WorldSetup world = MakeWorldSetup(fixture);

    // 横の位置の差は 94.517 - 69.783 = +24.734。
    DragWorld(fixture, {500, 400}, {560, 400});

    const auto ends = fixture.Sent<GizmoEnd>();
    REQUIRE(ends.size() == 1);
    REQUIRE(ends[0].rects.size() == 1);
    CheckVector2(ends[0].rects[0].size_delta, {100.0f, 50.0f});
    CheckVector2(ends[0].rects[0].anchored_position, {74.734f, 0.0f});
    CheckVector2(world.element.Read<RectTransform>().anchored_position, {74.734f, 0.0f});
}

TEST_CASE("ui: world anchor")
{
    UiGizmoFixture fixture;
    const WorldSetup world = MakeWorldSetup(fixture);

    // アンカーの中心の印。親の局所座標の差は +69.783（幅 400 の 0.17446）。
    DragWorld(fixture, {400, 400}, {500, 400});

    const RectTransform& rect = world.element.Read<RectTransform>();
    CHECK(std::abs(rect.anchor_min.x - 0.67446f) <= 0.0001f);
    CHECK(std::abs(rect.anchor_max.x - 0.67446f) <= 0.0001f);
    CHECK(std::abs(rect.anchor_min.y - 0.5f) <= 0.0001f);
    CHECK(std::abs(rect.anchor_max.y - 0.5f) <= 0.0001f);
    CheckVector2(rect.anchored_position, {-19.783f, 0.0f});
    CheckVector2(rect.size_delta, {100.0f, 50.0f});
}

TEST_CASE("ui: world child tilted ninety degrees has handles")
{
    UiGizmoFixture fixture;
    // Canvas に対して Y に 90 度。Canvas の面ではつぶれるが、3D では見えている。
    const WorldSetup world =
        MakeWorldSetup(fixture, {0.0f, 0.0f}, {.local_rotation = {0.0f, 0.70710678f, 0.0f, 0.70710678f}});
    fixture.Frame();

    const auto view = SDEngine::EditorLink::MakeUiHandleView(fixture.ui.scene, world.element.GetGuid());
    REQUIRE(view.has_value());
    // 左の辺は、画面の x 476.98 に出る。
    CHECK(SDEngine::EditorLink::HitTestUiHandles(*view, fixture.camera, UI_VIEW_SIZE, UI_VIEW_SIZE, 477.0f, 400.0f) ==
          SDEngine::EditorLink::UiHandle::Left);
}

namespace
{
    // ギズモの X の軸を、右へ 40 px 引く。
    void DragAxisX(UiGizmoFixture& fixture)
    {
        const auto points = fixture.gizmo.GetScreenPoints(fixture.camera, UI_VIEW_SIZE, UI_VIEW_SIZE);
        REQUIRE(points.visible);
        const Float2 start = points.axes[0];
        fixture.MoveTo(start);
        fixture.Frame();
        fixture.Press(start);
        fixture.Frame();
        for (int32_t step = 1; step <= 4; ++step)
        {
            fixture.MoveTo({start.x + 10.0f * static_cast<float>(step), start.y});
            fixture.Frame();
        }
        fixture.Release({start.x + 40.0f, start.y});
        fixture.Frame();
    }

    [[nodiscard]] bool IsGizmoVisible(UiGizmoFixture& fixture, const std::vector<Guid>& selection, GizmoTool tool)
    {
        fixture.Select(selection);
        fixture.gizmo.SetTool(tool, {}, {});
        fixture.Frame();
        return fixture.gizmo.GetScreenPoints(fixture.camera, UI_VIEW_SIZE, UI_VIEW_SIZE).visible;
    }

    [[nodiscard]] Matrix4x4 RotateZThirty()
    {
        return SDEngine::MakeRotation(SDEngine::Float4{0.0f, 0.0f, AroundAxis(2, 30.0f).z, AroundAxis(2, 30.0f).w});
    }
}

TEST_CASE("ui: world child gizmo sits at the pivot")
{
    UiGizmoFixture fixture;
    const WorldSetup world = MakeWorldSetup(fixture);

    // 要素の Pivot は、ワールドで (0.5, 0, 3.1340)。画面の x は 400 + 400 * 0.5 / 3.1340。
    for (const GizmoTool tool : {GizmoTool::Rotate, GizmoTool::Scale})
    {
        for (const GizmoPivot pivot : {GizmoPivot::Pivot, GizmoPivot::Center})
        {
            fixture.gizmo.SetTool(tool, pivot, GizmoSpace::Global);
            fixture.Frame();
            const auto points = fixture.gizmo.GetScreenPoints(fixture.camera, UI_VIEW_SIZE, UI_VIEW_SIZE);
            REQUIRE(points.visible);
            CHECK(std::abs(points.center.x - 463.82f) <= TOLERANCE);
            CHECK(std::abs(points.center.y - 400.0f) <= TOLERANCE);
        }
    }
}

TEST_CASE("ui: world child rotate and scale")
{
    UiGizmoFixture fixture;
    const WorldSetup world = MakeWorldSetup(fixture);
    fixture.Frame();

    SUBCASE("rotate local")
    {
        const Transform result =
            DragDirectly(fixture.ui.scene, world.element, GizmoTool::Rotate, GizmoSpace::Local, RotateZThirty());
        CheckQuaternion(result.local_rotation, {0.0f, 0.0f, 0.258819f, 0.965926f});
        CheckVector3(result.local_scale, {1.0f, 1.0f, 1.0f});
        CheckVector3(result.local_position, {0.0f, 0.0f, 0.0f});
    }
    SUBCASE("rotate global")
    {
        const Transform result =
            DragDirectly(fixture.ui.scene, world.element, GizmoTool::Rotate, GizmoSpace::Global, RotateZThirty());
        CheckQuaternion(result.local_rotation, {-0.224144f, 0.0f, 0.129410f, 0.965926f});
        CheckVector3(result.local_scale, {1.0f, 1.0f, 1.0f});
        CheckVector3(result.local_position, {0.0f, 0.0f, 0.0f});
    }
    SUBCASE("scale local")
    {
        const Transform result = DragDirectly(fixture.ui.scene, world.element, GizmoTool::Scale, GizmoSpace::Local,
                                              SDEngine::MakeScaling({1.5f, 1.0f, 1.0f}));
        CheckVector3(result.local_scale, {1.5f, 1.0f, 1.0f});
        CheckQuaternion(result.local_rotation, {0.0f, 0.0f, 0.0f, 1.0f});
        CheckVector3(result.local_position, {0.0f, 0.0f, 0.0f});
    }
}

TEST_CASE("ui: world root canvas uses the transform gizmo")
{
    UiGizmoFixture fixture;
    const WorldSetup world = MakeWorldSetup(fixture);
    fixture.Select({world.canvas.GetGuid()});
    fixture.Frame();

    const auto points = fixture.gizmo.GetScreenPoints(fixture.camera, UI_VIEW_SIZE, UI_VIEW_SIZE);
    REQUIRE(points.visible);
    CHECK(std::abs(points.center.x - 400.0f) <= TOLERANCE);
    CHECK(std::abs(points.center.y - 400.0f) <= TOLERANCE);

    DragAxisX(fixture);

    const auto begins = fixture.Sent<GizmoBegin>();
    REQUIRE(begins.size() == 1);
    CHECK(begins[0].entities.size() == 1);
    CHECK(begins[0].rects.empty());
    const Vector3 position = world.canvas.Read<Transform>().local_position;
    CHECK(std::abs(position.x) + std::abs(position.y) + std::abs(position.z - 4.0f) > 0.01f);
}

TEST_CASE("ui: world root canvas drag values")
{
    UiGizmoFixture fixture;
    const WorldSetup world = MakeWorldSetup(fixture);
    fixture.Frame();
    const Quaternion start_rotation{0.0f, 0.5f, 0.0f, 0.8660254f};

    SUBCASE("move")
    {
        const Transform result = DragDirectly(fixture.ui.scene, world.canvas, GizmoTool::Move, GizmoSpace::Local,
                                              SDEngine::MakeTranslation({1.0f, 0.0f, 0.0f}));
        CheckVector3(result.local_position, {0.5f, 0.0f, 3.133975f});
        CheckQuaternion(result.local_rotation, start_rotation);
        CheckVector3(result.local_scale, {0.02f, 0.02f, 0.02f});
    }
    SUBCASE("rotate")
    {
        const Transform result =
            DragDirectly(fixture.ui.scene, world.canvas, GizmoTool::Rotate, GizmoSpace::Local, RotateZThirty());
        CheckQuaternion(result.local_rotation, {0.129410f, 0.482963f, 0.224144f, 0.836516f});
        CheckVector3(result.local_position, {0.0f, 0.0f, 4.0f});
        CheckVector3(result.local_scale, {0.02f, 0.02f, 0.02f});
    }
    SUBCASE("scale")
    {
        const Transform result = DragDirectly(fixture.ui.scene, world.canvas, GizmoTool::Scale, GizmoSpace::Local,
                                              SDEngine::MakeScaling({1.5f, 1.0f, 1.0f}));
        CheckVector3(result.local_scale, {0.03f, 0.02f, 0.02f});
        CheckVector3(result.local_position, {0.0f, 0.0f, 4.0f});
        CheckQuaternion(result.local_rotation, start_rotation);
    }
}

TEST_CASE("ui: gizmo for selections with a world root canvas")
{
    UiGizmoFixture fixture;
    const WorldSetup world = MakeWorldSetup(fixture);
    Entity other =
        fixture.ui.Make(std::nullopt, {.local_position = {-1.0f, 0.0f, 4.0f}, .local_scale = {0.02f, 0.02f, 0.02f}});
    other.Add(RectTransform{.size_delta = {400.0f, 200.0f}});
    other.Add(SDEngine::Scene::Canvas{.render_mode = SDEngine::Scene::CanvasRenderMode::WorldSpace});
    const Entity other_child = fixture.ui.MakeImage(other);
    const Entity plain = fixture.ui.Make(std::nullopt, {.local_position = {1.0f, 0.0f, 4.0f}});
    const Guid root = world.canvas.GetGuid();

    for (const GizmoTool tool : {GizmoTool::Move, GizmoTool::Rotate, GizmoTool::Scale})
    {
        CAPTURE(static_cast<int32_t>(tool));
        CHECK(IsGizmoVisible(fixture, {root}, tool));
        CHECK(IsGizmoVisible(fixture, {root, other.GetGuid()}, tool));
        CHECK(IsGizmoVisible(fixture, {root, plain.GetGuid()}, tool));
        // 画面の UI の根と子。
        CHECK_FALSE(IsGizmoVisible(fixture, {root, fixture.canvas->GetGuid()}, tool));
        CHECK_FALSE(IsGizmoVisible(fixture, {root, fixture.element->GetGuid()}, tool));
        // 自分の子と、もう 1 枚の Canvas の子。
        CHECK_FALSE(IsGizmoVisible(fixture, {root, world.element.GetGuid()}, tool));
        CHECK_FALSE(IsGizmoVisible(fixture, {root, other_child.GetGuid()}, tool));
    }

    REQUIRE(IsGizmoVisible(fixture, {root, plain.GetGuid()}, GizmoTool::Move));
    DragAxisX(fixture);

    const auto begins = fixture.Sent<GizmoBegin>();
    REQUIRE(begins.size() == 1);
    CHECK(begins[0].entities.size() == 2);
    CHECK(begins[0].rects.empty());
    const Vector3 canvas_position = world.canvas.Read<Transform>().local_position;
    const Vector3 plain_position = plain.Read<Transform>().local_position;
    const Vector3 canvas_change{canvas_position.x, canvas_position.y, canvas_position.z - 4.0f};
    CheckVector3({plain_position.x - 1.0f, plain_position.y, plain_position.z - 4.0f}, canvas_change);
    CHECK(std::abs(canvas_change.x) + std::abs(canvas_change.y) + std::abs(canvas_change.z) > 0.01f);
}

TEST_CASE("ui: overlay root canvas still has no gizmo")
{
    UiGizmoFixture fixture;
    fixture.Select({fixture.canvas->GetGuid()});

    for (const GizmoTool tool : {GizmoTool::Move, GizmoTool::Rotate, GizmoTool::Scale})
    {
        CHECK_FALSE(IsGizmoVisible(fixture, {fixture.canvas->GetGuid()}, tool));
        // 板の中心。3D の物なら、ここにギズモが出る。
        fixture.Press({400, 400});
        fixture.MoveTo({440, 400});
        fixture.Frame();
        fixture.Release({440, 400});
        fixture.Frame();
    }

    CHECK(fixture.Sent<GizmoBegin>().empty());
}
