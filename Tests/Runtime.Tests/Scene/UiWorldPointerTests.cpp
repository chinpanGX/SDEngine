#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <initializer_list>
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/AssetRegistry.h"
#include "Asset/Font/FontLibrary.h"
#include "Common/AllocationCounter.h"
#include "Core/TaskScheduler.h"
#include "EditorLink/UiSceneFixture.h"
#include "RenderPipeline/Passes/DeferredPassData.h"
#include "RenderPipeline/Passes/TransparentPass.h"
#include "RenderPipeline/UI/UiDrawList.h"
#include "Scene/Camera.h"
#include "Scene/Input.h"
#include "Scene/MeshFilter.h"
#include "Scene/MeshRenderer.h"
#include "Scene/PlayController.h"
#include "Scene/PlayInput.h"
#include "Scene/SystemRegistry.h"
#include "Scene/SystemRunner.h"
#include "Scene/SystemSchedule.h"
#include "Scene/UI/Button.h"
#include "Scene/UI/InputField.h"
#include "Scene/UI/InputFieldState.h"
#include "Scene/UI/RectMask2D.h"
#include "Scene/UI/ScrollRect.h"
#include "Scene/UI/ScrollRectState.h"
#include "Scene/UI/Scrollbar.h"
#include "Scene/UI/SelectableState.h"
#include "Scene/UI/Slider.h"
#include "Scene/UI/Text.h"
#include "Scene/UI/Toggle.h"
#include "Scene/UI/UiFonts.h"
#include "Scene/UI/UiHitTest.h"
#include "Scene/UI/UiRay.h"
#include "Scene/UI/UiWorldCanvas.h"

// World Space の Canvas の部品を、Main Camera を通るレイで選び、動かす。期待値は手で計算した値。
// カメラは原点から +Z を向き、画面 800 × 800、画角 90 度。画面 (x, y) の向きは ((x − 400) / 400, (400 − y) / 400, 1)。
namespace
{
    using SDEngine::Guid;
    using SDEngine::InputEvent;
    using SDEngine::InputEventType;
    using SDEngine::MouseButton;
    using SDEngine::Quaternion;
    using SDEngine::Vector2;
    using SDEngine::Vector3;
    using SDEngine::Scene::Canvas;
    using SDEngine::Scene::CanvasRenderMode;
    using SDEngine::Scene::Entity;
    using SDEngine::Scene::EntityInfo;
    using SDEngine::Scene::Image;
    using SDEngine::Scene::InputField;
    using SDEngine::Scene::InputFieldState;
    using SDEngine::Scene::RectTransform;
    using SDEngine::Scene::ScrollRectState;
    using SDEngine::Scene::Slider;
    using SDEngine::Scene::Transform;
    using SDEngine::Scene::UiLayoutResult;
    using SDEngine::Scene::UiPlaneHit;
    using SDEngine::Scene::UiRay;
    using SDEngine::Scene::UiWorldCanvas;
    using SDEngine::Scene::WasChangedByUser;
    using SDEngine::Scene::WasClicked;

    constexpr float TOLERANCE = 0.01f;
    constexpr int32_t LEFT = 0x01;

    void CheckNear(float value, float expected, float tolerance = TOLERANCE)
    {
        CAPTURE(value);
        CAPTURE(expected);
        CHECK(std::abs(value - expected) <= tolerance);
    }

    void CheckNear(const Vector2& value, const Vector2& expected, float tolerance = TOLERANCE)
    {
        CheckNear(value.x, expected.x, tolerance);
        CheckNear(value.y, expected.y, tolerance);
    }

    void CheckNear(const Vector3& value, const Vector3& expected)
    {
        CheckNear(value.x, expected.x, 0.0001f);
        CheckNear(value.y, expected.y, 0.0001f);
        CheckNear(value.z, expected.z, 0.0001f);
    }

    float HalfRadians(float degrees)
    {
        return degrees * 3.14159265f / 360.0f;
    }

    Quaternion TurnX(float degrees)
    {
        return {std::sin(HalfRadians(degrees)), 0.0f, 0.0f, std::cos(HalfRadians(degrees))};
    }

    Quaternion TurnY(float degrees)
    {
        return {0.0f, std::sin(HalfRadians(degrees)), 0.0f, std::cos(HalfRadians(degrees))};
    }

    Quaternion TurnZ(float degrees)
    {
        return {0.0f, 0.0f, std::sin(HalfRadians(degrees)), std::cos(HalfRadians(degrees))};
    }

    // 1 単位が 1 px になる正面の Canvas。画面の x 200〜600、y 300〜500 に出る。
    Transform Front(const Vector3& position = {0.0f, 0.0f, 4.0f}, const Quaternion& rotation = {})
    {
        return {.local_position = position, .local_rotation = rotation, .local_scale = {0.01f, 0.01f, 0.01f}};
    }

    // Canvas の右へ u m 進んだ点が (0.5u, 0, 4 − 0.8660u) になる、回した Canvas。
    Transform Turned(float degrees = 60.0f)
    {
        return {.local_position = {0.0f, 0.0f, 4.0f},
                .local_rotation = TurnY(degrees),
                .local_scale = {0.02f, 0.02f, 0.02f}};
    }

    RectTransform Sized(float width, float height, const Vector2& position = {})
    {
        return {.anchored_position = position, .size_delta = {width, height}};
    }

    RectTransform Stretched()
    {
        return {.anchor_min = {0.0f, 0.0f}, .anchor_max = {1.0f, 1.0f}, .size_delta = {0.0f, 0.0f}};
    }

    // 再生中で、フォーカスを持った状態から始める。登録されたシステムを、ランタイムと同じ SystemRunner で回す。
    struct WorldPointerFixture
    {
        WorldPointerFixture()
        {
            std::vector<SDEngine::Scene::SystemDesc> table;
            for (const char* name :
                 {"PlayInputSystem", "UiPointerSystem", "UiScrollSystem", "UiSelectableSystem", "UiToggleSystem",
                  "UiSliderSystem", "UiScrollbarSystem", "UiInputFieldSystem", "TransformSystem",
                  "UiToggleVisualSystem", "UiSliderVisualSystem", "UiInputFieldVisualSystem", "UiSelectableColorSystem",
                  "UiLayoutSystem", "UiInputFieldLayoutSystem"})
            {
                CAPTURE(name);
                const auto desc = SDEngine::Scene::SystemRegistry::Get().Find(name);
                REQUIRE(desc.has_value());
                table.push_back(desc->get());
            }
            const auto schedule = SDEngine::Scene::BuildSchedule(table);
            REQUIRE(schedule.has_value());
            this->runner.emplace(*schedule);
            this->controller.SetState(SDEngine::Scene::PlayState::Playing);
            SDEngine::Scene::SetUiFonts(&this->fonts);
            this->camera = this->ui.Make();
            this->SetUpCamera(*this->camera, "MainCamera");
            this->play_input.collector.Collect(std::initializer_list<InputEvent>{
                {.type = InputEventType::FocusGained}, {.type = InputEventType::MouseMove, .x = 10.0f, .y = 10.0f}});
        }

        ~WorldPointerFixture()
        {
            SDEngine::Scene::SetUiFonts(nullptr);
        }

        WorldPointerFixture(const WorldPointerFixture&) = delete;
        WorldPointerFixture& operator=(const WorldPointerFixture&) = delete;

        void SetUpCamera(Entity entity, const char* tag)
        {
            entity.Get<EntityInfo>().tag_string = tag;
            entity.Add(
                SDEngine::Scene::Camera{.field_of_view = 90.0f, .near_clip_plane = 0.3f, .far_clip_plane = 1000.0f});
        }

        void RemoveCamera()
        {
            this->ui.scene.DestroyEntity(*this->camera);
            this->camera.reset();
        }

        Entity MakeCanvas(const Transform& transform, const Vector2& size = {400.0f, 200.0f}, int32_t sorting_order = 0)
        {
            Entity entity = this->ui.Make(std::nullopt, transform);
            entity.Add(Canvas{.render_mode = CanvasRenderMode::WorldSpace, .sorting_order = sorting_order});
            entity.Add(RectTransform{.size_delta = size});
            return entity;
        }

        // 全面の Image を持つ Canvas を作り、その Image を返す。
        Entity MakeCanvasImage(const Transform& transform, const Vector2& size = {400.0f, 200.0f},
                               int32_t sorting_order = 0)
        {
            return this->ui.MakeImage(this->MakeCanvas(transform, size, sorting_order), Stretched());
        }

        // 塗りの親が自分なので、値は自分の四角の中の割合で決まる。
        Entity MakeSlider(Entity canvas)
        {
            Entity entity = this->ui.MakeImage(canvas, Sized(200.0f, 20.0f));
            Slider slider;
            slider.fill_rect = {this->ui.MakeRect(entity).GetGuid()};
            slider.max_value = 10.0f;
            entity.Add(slider);
            return entity;
        }

        Entity MakeField(Entity canvas, const char* value)
        {
            Entity entity = this->ui.MakeImage(canvas, Sized(200.0f, 30.0f));
            Entity text = this->ui.MakeRect(entity, Stretched());
            text.Add(SDEngine::Scene::Text{.font_size = 20.0f,
                                           .vertical_alignment = SDEngine::Scene::TextVerticalAlignment::Middle});
            InputField field;
            field.target_graphic = {entity.GetGuid()};
            field.text = value;
            field.text_component = {text.GetGuid()};
            entity.Add(field);
            return entity;
        }

        void RunFrame()
        {
            this->scheduler.BeginFrame();
            this->play_input.play_state = this->controller.GetState();
            this->runner->Run(this->ui.scene, this->controller.BeginFrame(), 0.125f, &this->play_input);
        }

        void Send(std::initializer_list<InputEvent> events)
        {
            this->play_input.collector.Collect(events);
            this->RunFrame();
        }

        void Press(float x, float y = 400.0f)
        {
            this->Send({{.type = InputEventType::MouseMove, .x = x, .y = y},
                        {.type = InputEventType::MouseDown, .button = MouseButton::Left}});
        }

        void Move(float x, float y = 400.0f)
        {
            this->Send({{.type = InputEventType::MouseMove, .x = x, .y = y}});
        }

        void Release()
        {
            this->Send({{.type = InputEventType::MouseUp, .button = MouseButton::Left}});
        }

        // 最後に回したフレームの配置で、その点の UI を探す。
        [[nodiscard]] Guid HitAt(float x, float y = 400.0f)
        {
            return SDEngine::Scene::FindTopRaycastTarget(this->ui.scene, {x, y});
        }

        [[nodiscard]] std::optional<UiPlaneHit> Intersect(Entity element, float x, float y)
        {
            const std::optional<UiRay> ray = SDEngine::Scene::ScreenToRay(this->ui.scene, {x, y});
            const UiLayoutResult& layout = element.Read<UiLayoutResult>();
            const std::optional<Entity> canvas = this->ui.scene.FindEntity(layout.canvas);
            REQUIRE(canvas.has_value());
            return ray ? SDEngine::Scene::IntersectUiPlane(layout, canvas->Read<UiWorldCanvas>().canvas_to_world, *ray)
                       : std::nullopt;
        }

        [[nodiscard]] std::optional<Vector2> ToLocal(Entity element, float x, float y = 400.0f)
        {
            return SDEngine::Scene::ScreenToLocal(this->ui.scene, element.Read<UiLayoutResult>(), {x, y});
        }

        [[nodiscard]] std::optional<Vector2> ToScreen(Entity element, const Vector2& local)
        {
            return SDEngine::Scene::LocalToScreen(this->ui.scene, element.Read<UiLayoutResult>(), local);
        }

        [[nodiscard]] bool IsLeftVisible() const
        {
            const SDEngine::Scene::Input input(&this->play_input);
            return this->play_input.down.Test(LEFT) || this->play_input.pressed.Test(LEFT) ||
                   this->play_input.released.Test(LEFT) || input.GetMouseButton(0) || input.GetMouseButtonDown(0) ||
                   input.GetMouseButtonUp(0);
        }

        SDEngine::TaskScheduler scheduler;
        std::optional<SDEngine::Scene::SystemRunner> runner;
        SDEngine::Tests::UiSceneFixture ui;
        SDEngine::Scene::PlayController controller;
        SDEngine::Scene::PlayInput play_input;
        SDEngine::Asset::AssetRegistry registry;
        SDEngine::Asset::FontLibrary fonts{this->registry, std::filesystem::path(),
                                           std::filesystem::path(SDENGINE_TESTS_DIR) / ".." / "Runtime" / "Resources"};
        std::optional<Entity> camera;
    };

    void CheckCaretRequest(const WorldPointerFixture& fixture, int32_t x, int32_t y, int32_t height)
    {
        const auto& request = fixture.play_input.text_input_request;
        CAPTURE(request.caret_x);
        CAPTURE(request.caret_y);
        CAPTURE(request.caret_height);
        CHECK(std::abs(request.caret_x - x) <= 1);
        CHECK(std::abs(request.caret_y - y) <= 1);
        CHECK(std::abs(request.caret_height - height) <= 1);
    }
}

TEST_CASE("ui world pointer: ray through the screen")
{
    WorldPointerFixture fixture;
    fixture.camera->Get<Transform>() = {
        .local_position = {1.0f, 2.0f, 3.0f}, .local_rotation = TurnY(90.0f), .local_scale = {2.0f, 2.0f, 2.0f}};
    fixture.RunFrame();
    const std::optional<UiRay> ray = SDEngine::Scene::ScreenToRay(fixture.ui.scene, {600.0f, 200.0f});
    REQUIRE(ray.has_value());
    CheckNear(ray->origin, {1.0f, 2.0f, 3.0f});
    CheckNear(ray->direction, {1.0f, 0.5f, -0.5f});
    CHECK(ray->near_depth == 0.3f);
    CHECK(ray->far_depth == 1000.0f);
}

TEST_CASE("ui world pointer: wide screen ray")
{
    WorldPointerFixture fixture;
    fixture.ui.scene.SetUiScreenSize({1600, 800});
    fixture.RunFrame();
    const std::optional<UiRay> ray = SDEngine::Scene::ScreenToRay(fixture.ui.scene, {1600.0f, 400.0f});
    REQUIRE(ray.has_value());
    CheckNear(ray->direction, {2.0f, 0.0f, 1.0f});
}

TEST_CASE("ui world pointer: camera without transform")
{
    for (const bool has_transform : {false, true})
    {
        CAPTURE(has_transform);
        WorldPointerFixture fixture;
        const Entity image = fixture.MakeCanvasImage(Front());
        if (has_transform)
        {
            fixture.camera->Get<Transform>().local_scale = {1.0f, 1.0f, 0.0f};
        }
        else
        {
            fixture.RemoveCamera();
            Entity camera = *fixture.ui.scene.CreateEntity(SDEngine::Tests::TestGuid(1000));
            camera.Add(EntityInfo{});
            fixture.SetUpCamera(camera, "MainCamera");
        }
        fixture.RunFrame();
        const std::optional<UiRay> ray = SDEngine::Scene::ScreenToRay(fixture.ui.scene, {400.0f, 400.0f});
        REQUIRE(ray.has_value());
        CheckNear(ray->origin, {0.0f, 0.0f, 0.0f});
        CheckNear(ray->direction, {0.0f, 0.0f, 1.0f});
        CHECK(fixture.HitAt(400.0f) == image.GetGuid());
    }
}

TEST_CASE("ui world pointer: hit on a rotated canvas")
{
    WorldPointerFixture fixture;
    const Entity image = fixture.MakeCanvasImage(Turned());
    fixture.RunFrame();
    const std::optional<UiPlaneHit> hit = fixture.Intersect(image, 560.0f, 320.0f);
    REQUIRE(hit.has_value());
    CheckNear(hit->local, {94.517f, 23.629f});
    CheckNear(hit->depth, 2.3629f);
    CHECK(hit->is_front);
}

TEST_CASE("ui world pointer: picks on a rotated canvas")
{
    WorldPointerFixture fixture;
    const Entity image = fixture.ui.MakeImage(fixture.MakeCanvas(Turned()), Sized(100.0f, 50.0f, Vector2{50.0f, 0.0f}));
    fixture.RunFrame();
    CHECK(fixture.HitAt(560.0f) == image.GetGuid());
    CHECK(fixture.HitAt(590.0f) == Guid{});
    CHECK(fixture.HitAt(560.0f, 320.0f) == image.GetGuid());
    CHECK(fixture.HitAt(560.0f, 310.0f) == Guid{});
}

TEST_CASE("ui world pointer: behind the camera")
{
    WorldPointerFixture fixture;
    const Entity image = fixture.MakeCanvasImage(Front({0.0f, 0.0f, -4.0f}));
    fixture.RunFrame();
    CHECK(fixture.HitAt(400.0f) == Guid{});
    CHECK_FALSE(fixture.ToLocal(image, 400.0f).has_value());
}

TEST_CASE("ui world pointer: back side is not hit")
{
    for (const float scale_z : {0.01f, 0.0f})
    {
        for (const bool is_back : {false, true})
        {
            CAPTURE(scale_z);
            CAPTURE(is_back);
            WorldPointerFixture fixture;
            Transform transform = Front({0.0f, 0.0f, 4.0f}, TurnY(is_back ? 180.0f : 0.0f));
            transform.local_scale.z = scale_z;
            const Entity image = fixture.MakeCanvasImage(transform);
            fixture.RunFrame();
            CHECK(fixture.HitAt(400.0f) == (is_back ? Guid{} : image.GetGuid()));
            // 裏でも交点はある。
            CHECK(fixture.ToLocal(image, 400.0f).has_value());
        }
    }
}

TEST_CASE("ui world pointer: parallel ray")
{
    Transform flat = Front();
    flat.local_scale = {0.0f, 1.0f, 1.0f};
    for (const Transform& transform :
         {Front({0.0f, 0.0f, 4.0f}, TurnY(90.0f)), Front({1.0f, 0.0f, 4.0f}, TurnY(90.0f)), flat})
    {
        WorldPointerFixture fixture;
        const Entity image = fixture.MakeCanvasImage(transform);
        fixture.RunFrame();
        CHECK(fixture.HitAt(400.0f) == Guid{});
        CHECK_FALSE(fixture.Intersect(image, 400.0f, 400.0f).has_value());
        CHECK_FALSE(fixture.ToLocal(image, 400.0f).has_value());
    }
}

TEST_CASE("ui world pointer: screen ui wins")
{
    WorldPointerFixture fixture;
    const Entity world = fixture.MakeCanvasImage(Front());
    Entity screen = fixture.ui.MakeImage(fixture.ui.MakeCanvas(), Sized(100.0f, 100.0f));
    fixture.RunFrame();
    CHECK(fixture.HitAt(400.0f) == screen.GetGuid());
    CHECK(fixture.HitAt(500.0f) == world.GetGuid());
    screen.Get<Image>().raycast_target = false;
    CHECK(fixture.HitAt(400.0f) == world.GetGuid());
}

TEST_CASE("ui world pointer: near canvas wins")
{
    for (const bool is_near_first : {false, true})
    {
        CAPTURE(is_near_first);
        WorldPointerFixture fixture;
        const Entity first = fixture.MakeCanvasImage(Front({0.0f, 0.0f, is_near_first ? 3.0f : 4.0f}));
        const Entity second = fixture.MakeCanvasImage(Front({0.0f, 0.0f, is_near_first ? 4.0f : 3.0f}));
        fixture.RunFrame();
        CHECK(fixture.HitAt(400.0f) == (is_near_first ? first : second).GetGuid());
    }
}

TEST_CASE("ui world pointer: sort order beats distance")
{
    for (const bool is_near_first : {false, true})
    {
        CAPTURE(is_near_first);
        WorldPointerFixture fixture;
        const Entity first = fixture.MakeCanvasImage(Front({0.0f, 0.0f, is_near_first ? 3.0f : 4.0f}), {400.0f, 200.0f},
                                                     is_near_first ? 0 : 10);
        const Entity second = fixture.MakeCanvasImage(Front({0.0f, 0.0f, is_near_first ? 4.0f : 3.0f}),
                                                      {400.0f, 200.0f}, is_near_first ? 10 : 0);
        fixture.RunFrame();
        CHECK(fixture.HitAt(400.0f) == (is_near_first ? second : first).GetGuid());
    }
}

TEST_CASE("ui world pointer: same rule as drawing")
{
    const Transform large_canvas{
        .local_position = {2.0f, 0.0f, 6.0f}, .local_rotation = TurnY(-45.0f), .local_scale = {0.02f, 0.02f, 0.02f}};
    const Transform small_canvas = Front({0.0f, 0.0f, 5.0f});
    for (const bool is_small_first : {false, true})
    {
        CAPTURE(is_small_first);
        WorldPointerFixture fixture;
        std::array<Entity, 2> images = {is_small_first ? fixture.MakeCanvasImage(small_canvas, {100.0f, 100.0f})
                                                       : fixture.MakeCanvasImage(large_canvas, {400.0f, 400.0f}),
                                        is_small_first ? fixture.MakeCanvasImage(large_canvas, {400.0f, 400.0f})
                                                       : fixture.MakeCanvasImage(small_canvas, {100.0f, 100.0f})};
        const uint32_t small_index = is_small_first ? 0 : 1;
        fixture.RunFrame();

        // 中心は小さい方が近く、レイの当たる所は大きい方が近い。
        const std::optional<UiPlaneHit> small_hit = fixture.Intersect(images[small_index], 400.0f, 400.0f);
        const std::optional<UiPlaneHit> large_hit = fixture.Intersect(images[1 - small_index], 400.0f, 400.0f);
        REQUIRE(small_hit.has_value());
        REQUIRE(large_hit.has_value());
        CheckNear(small_hit->depth, 5.0f);
        CheckNear(large_hit->depth, 4.0f);
        CHECK(fixture.HitAt(400.0f) == images[small_index].GetGuid());

        std::array<SDEngine::RenderPipeline::TransparentDrawItem, 2> items;
        for (uint32_t index = 0; index < 2; ++index)
        {
            const Entity canvas = *fixture.ui.scene.FindEntity(images[index].Read<UiLayoutResult>().canvas);
            const Vector3 center = canvas.Read<UiWorldCanvas>().center;
            items[index] = SDEngine::RenderPipeline::MakeUiCanvasDrawItem(
                {.center = {center.x, center.y, center.z}, .sorting_order = canvas.Read<Canvas>().sorting_order}, index,
                {0.0f, 0.0f, 0.0f}, index);
        }
        SDEngine::RenderPipeline::SortTransparentBackToFront(items);
        CHECK(items.back().ui_canvas == small_index);
    }
}

TEST_CASE("ui world pointer: objects do not block")
{
    WorldPointerFixture fixture;
    const Entity image = fixture.MakeCanvasImage(Front());
    Entity cube = fixture.ui.Make(std::nullopt, {.local_position = {0.0f, 0.0f, 2.0f}});
    cube.Add(SDEngine::Scene::MeshFilter{
        .mesh = {.guid = *Guid::Parse("5d3e0000000000000000000000000001"), .file_id = 10202}});
    cube.Add(SDEngine::Scene::MeshRenderer{});
    fixture.RunFrame();
    CHECK(fixture.HitAt(400.0f) == image.GetGuid());
}

TEST_CASE("ui world pointer: rect mask clips the hit")
{
    WorldPointerFixture fixture;
    Entity mask = fixture.ui.MakeRect(fixture.MakeCanvas(Front()), Sized(100.0f, 100.0f));
    mask.Add(SDEngine::Scene::RectMask2D{});
    const Entity image = fixture.ui.MakeImage(mask, Sized(200.0f, 100.0f));
    fixture.RunFrame();
    CHECK(fixture.HitAt(440.0f) == image.GetGuid());
    CHECK(fixture.HitAt(460.0f) == Guid{});
}

TEST_CASE("ui world pointer: rotated rect mask")
{
    WorldPointerFixture fixture;
    Entity mask =
        fixture.ui.MakeRect(fixture.MakeCanvas(Front()), Sized(100.0f, 100.0f), {.local_rotation = TurnZ(30.0f)});
    mask.Add(SDEngine::Scene::RectMask2D{});
    const Entity image = fixture.ui.MakeImage(mask, Sized(300.0f, 300.0f));
    fixture.RunFrame();
    CHECK(fixture.HitAt(400.0f) == image.GetGuid());
    // 切り取る四角の中だが、回した枠の外。
    CHECK(SDEngine::Scene::IsInsideClip(image.Read<UiLayoutResult>(), {200.0f, 35.0f}));
    CHECK(fixture.HitAt(400.0f, 465.0f) == Guid{});
}

TEST_CASE("ui world pointer: slider drag")
{
    WorldPointerFixture fixture;
    const Entity slider = fixture.MakeSlider(fixture.MakeCanvas(Turned()));
    fixture.RunFrame();
    fixture.Press(400.0f);
    CheckNear(slider.Read<Slider>().value, 5.0f);
    fixture.Move(560.0f);
    CheckNear(slider.Read<Slider>().value, 9.7258f);
}

TEST_CASE("ui world pointer: scroll drag")
{
    WorldPointerFixture fixture;
    Entity scroll = fixture.ui.MakeImage(fixture.MakeCanvas(Turned()), Sized(200.0f, 100.0f));
    const Entity content = fixture.ui.MakeRect(scroll, Sized(400.0f, 400.0f));
    scroll.Add(SDEngine::Scene::ScrollRect{.content = {content.GetGuid()},
                                           .movement_type = SDEngine::Scene::ScrollMovementType::Unrestricted,
                                           .inertia = false});
    fixture.RunFrame();
    fixture.Press(400.0f);
    CheckNear(scroll.Read<ScrollRectState>().offset, {0.0f, 0.0f});
    fixture.Move(400.0f, 380.0f);
    CHECK(scroll.Read<ScrollRectState>().is_dragging);
    CheckNear(scroll.Read<ScrollRectState>().offset, {0.0f, 0.0f});
    fixture.Move(560.0f, 320.0f);
    CheckNear(scroll.Read<ScrollRectState>().offset, {94.517f, 13.629f});
    fixture.RunFrame();
    CheckNear(scroll.Read<ScrollRectState>().offset, {94.517f, 13.629f});
}

TEST_CASE("ui world pointer: scrollbar drag")
{
    WorldPointerFixture fixture;
    Entity bar = fixture.ui.MakeImage(fixture.MakeCanvas(Turned()), Sized(200.0f, 20.0f));
    SDEngine::Scene::Scrollbar settings;
    settings.handle_rect = {fixture.ui.MakeImage(bar, Sized(0.0f, 0.0f)).GetGuid()};
    settings.value = 0.5f;
    settings.size = 0.5f;
    bar.Add(settings);
    fixture.RunFrame();
    fixture.Press(420.0f);
    CheckNear(bar.Read<SDEngine::Scene::Scrollbar>().value, 0.5f, 0.0005f);
    fixture.Move(480.0f);
    CheckNear(bar.Read<SDEngine::Scene::Scrollbar>().value, 0.9101f, 0.0005f);
    fixture.RunFrame();
    CheckNear(bar.Read<SDEngine::Scene::Scrollbar>().value, 0.9101f, 0.0005f);
}

TEST_CASE("ui world pointer: drag continues outside and behind")
{
    WorldPointerFixture fixture;
    Entity canvas = fixture.MakeCanvas(Turned());
    const Entity slider = fixture.MakeSlider(canvas);
    const auto check_value = [&slider](float expected) { CheckNear(slider.Read<Slider>().value, expected); };
    fixture.RunFrame();
    fixture.Press(400.0f);
    check_value(5.0f);
    fixture.Move(700.0f);
    check_value(10.0f);
    fixture.Move(200.0f);
    check_value(0.0f);
    fixture.Move(440.0f);
    check_value(6.7047f);

    // 面と平行なレイでは、値もドラッグも変えない。
    canvas.Get<Transform>() = Front({1.0f, 0.0f, 4.0f}, TurnY(90.0f));
    fixture.RunFrame();
    check_value(6.7047f);
    fixture.Move(400.0f);
    CHECK_FALSE(fixture.ToLocal(slider, 400.0f).has_value());
    check_value(6.7047f);

    // 裏へ回っても、離すまで続ける。
    canvas.Get<Transform>() = Turned(240.0f);
    fixture.RunFrame();
    check_value(6.7047f);
    fixture.Move(440.0f);
    check_value(3.2953f);
}

TEST_CASE("ui world pointer: hides mouse input")
{
    WorldPointerFixture fixture;
    fixture.MakeCanvasImage(Front());
    fixture.RunFrame();
    fixture.Press(400.0f);
    CHECK_FALSE(fixture.IsLeftVisible());
    fixture.Move(700.0f, 700.0f);
    CHECK_FALSE(fixture.IsLeftVisible());
    fixture.Release();
    CHECK_FALSE(fixture.IsLeftVisible());
    fixture.Press(700.0f, 700.0f);
    CHECK(fixture.IsLeftVisible());
}

TEST_CASE("ui world pointer: button click")
{
    WorldPointerFixture fixture;
    Entity button = fixture.ui.MakeImage(fixture.MakeCanvas(Turned()), Sized(100.0f, 50.0f));
    SDEngine::Scene::Button settings;
    settings.target_graphic = {button.GetGuid()};
    button.Add(settings);
    fixture.RunFrame();
    fixture.Press(440.0f);
    CHECK_FALSE(WasClicked(button));
    fixture.Release();
    CHECK(WasClicked(button));
    fixture.RunFrame();
    CHECK_FALSE(WasClicked(button));

    fixture.Press(440.0f);
    fixture.Move(590.0f);
    CHECK_FALSE(WasClicked(button));
    fixture.Release();
    CHECK_FALSE(WasClicked(button));
}

TEST_CASE("ui world pointer: toggle click")
{
    WorldPointerFixture fixture;
    Entity toggle = fixture.ui.MakeImage(fixture.MakeCanvas(Turned()), Sized(100.0f, 50.0f));
    toggle.Add(SDEngine::Scene::Toggle{});
    fixture.RunFrame();
    fixture.Press(440.0f);
    CHECK_FALSE(toggle.Read<SDEngine::Scene::Toggle>().is_on);
    CHECK_FALSE(WasChangedByUser(toggle));
    fixture.Release();
    CHECK(toggle.Read<SDEngine::Scene::Toggle>().is_on);
    CHECK(WasChangedByUser(toggle));
    fixture.RunFrame();
    CHECK(toggle.Read<SDEngine::Scene::Toggle>().is_on);
    CHECK_FALSE(WasChangedByUser(toggle));
}

TEST_CASE("ui world pointer: no main camera")
{
    for (const bool has_untagged_camera : {false, true})
    {
        CAPTURE(has_untagged_camera);
        WorldPointerFixture fixture;
        const Entity world = fixture.MakeCanvasImage(Front());
        const Entity screen =
            fixture.ui.MakeImage(fixture.ui.MakeCanvas(), RectTransform{.anchor_min = {0.0f, 0.0f},
                                                                        .anchor_max = {0.0f, 0.0f},
                                                                        .anchored_position = {50.0f, 50.0f},
                                                                        .size_delta = {100.0f, 100.0f}});
        fixture.RemoveCamera();
        if (has_untagged_camera)
        {
            fixture.SetUpCamera(fixture.ui.Make(), "Untagged");
        }
        fixture.RunFrame();
        fixture.Press(50.0f, 750.0f);
        CHECK(fixture.play_input.ui_pointer.hit == screen.GetGuid());
        fixture.Release();
        fixture.Press(400.0f);
        CHECK(fixture.play_input.ui_pointer.hit == Guid{});
        CHECK_FALSE(SDEngine::Scene::ScreenToRay(fixture.ui.scene, {400.0f, 400.0f}).has_value());
        CHECK_FALSE(fixture.ToLocal(world, 400.0f).has_value());
        CHECK_FALSE(fixture.ToScreen(world, {0.0f, 0.0f}).has_value());
    }
}

TEST_CASE("ui world pointer: camera removed while dragging")
{
    WorldPointerFixture fixture;
    const Entity slider = fixture.MakeSlider(fixture.MakeCanvas(Turned()));
    fixture.RunFrame();
    fixture.Press(400.0f);
    fixture.Move(440.0f);
    CheckNear(slider.Read<Slider>().value, 6.7047f);
    fixture.RemoveCamera();
    fixture.RunFrame();
    CheckNear(slider.Read<Slider>().value, 6.7047f);
    fixture.Move(560.0f);
    CheckNear(slider.Read<Slider>().value, 6.7047f);
}

TEST_CASE("ui world pointer: local to screen")
{
    SUBCASE("rotated canvas")
    {
        WorldPointerFixture fixture;
        const Entity image = fixture.MakeCanvasImage(Turned());
        fixture.RunFrame();
        const std::optional<Vector2> screen = fixture.ToScreen(image, {94.517f, 23.629f});
        REQUIRE(screen.has_value());
        CheckNear(*screen, {560.0f, 320.0f}, 0.05f);
    }
    SUBCASE("outside the depth range")
    {
        for (const float z : {-4.0f, 0.2f})
        {
            CAPTURE(z);
            WorldPointerFixture fixture;
            const Entity image = fixture.MakeCanvasImage(Front({0.0f, 0.0f, z}));
            fixture.RunFrame();
            CHECK_FALSE(fixture.ToScreen(image, {0.0f, 0.0f}).has_value());
        }
    }
    SUBCASE("empty screen")
    {
        WorldPointerFixture fixture;
        const Entity image = fixture.MakeCanvasImage(Front());
        fixture.RunFrame();
        fixture.ui.scene.SetUiScreenSize({0, 0});
        CHECK_FALSE(fixture.ToScreen(image, {0.0f, 0.0f}).has_value());
        CHECK_FALSE(SDEngine::Scene::ScreenToRay(fixture.ui.scene, {0.0f, 0.0f}).has_value());
    }
    SUBCASE("screen ui")
    {
        WorldPointerFixture fixture;
        const Entity image = fixture.ui.MakeImage(fixture.ui.MakeCanvasWithScaleTwo(), Sized(100.0f, 100.0f),
                                                  {.local_rotation = TurnZ(30.0f)});
        fixture.RunFrame();
        const std::optional<Vector2> screen = fixture.ToScreen(image, {12.0f, -7.0f});
        REQUIRE(screen.has_value());
        const std::optional<Vector2> local = fixture.ToLocal(image, screen->x, screen->y);
        REQUIRE(local.has_value());
        CheckNear(*local, {12.0f, -7.0f});
    }
}

TEST_CASE("ui world pointer: input field caret")
{
    WorldPointerFixture fixture;
    const Entity field = fixture.MakeField(fixture.MakeCanvas(Turned()), "田中一二三");
    fixture.RunFrame();
    fixture.Press(340.0f);
    CHECK(field.Read<InputFieldState>().editor.GetCaret().offset == 3);
    fixture.Move(360.0f);
    CHECK(field.Read<InputFieldState>().editor.GetSelection().begin == 3);
    CHECK(field.Read<InputFieldState>().editor.GetSelection().end == 9);
}

TEST_CASE("ui world pointer: candidate window follows the caret")
{
    WorldPointerFixture fixture;
    Entity canvas = fixture.MakeCanvas(Front());
    fixture.MakeField(canvas, "");
    fixture.RunFrame();
    fixture.Press(400.0f);
    CheckCaretRequest(fixture, 300, 386, 29);
    canvas.Get<Transform>() = Front({0.0f, 0.0f, 8.0f});
    fixture.RunFrame();
    CheckCaretRequest(fixture, 350, 393, 14);
}

TEST_CASE("ui world pointer: candidate window keeps its place")
{
    WorldPointerFixture fixture;
    Entity canvas = fixture.MakeCanvas(Front());
    fixture.MakeField(canvas, "");
    fixture.RunFrame();
    fixture.Press(400.0f);
    CheckCaretRequest(fixture, 300, 386, 29);
    // カメラの後ろ。次の 2 つは、カーソルの上端と下端の片方だけが near より手前。
    for (const Transform& transform : {Front({0.0f, 0.0f, -4.0f}), Front({0.0f, 0.0f, 0.3f}, TurnX(90.0f)),
                                       Front({0.0f, 0.0f, 0.3f}, TurnX(-90.0f))})
    {
        canvas.Get<Transform>() = transform;
        fixture.RunFrame();
        CheckCaretRequest(fixture, 300, 386, 29);
    }
    canvas.Get<Transform>() = Front();
    fixture.RemoveCamera();
    fixture.RunFrame();
    CheckCaretRequest(fixture, 300, 386, 29);
}

TEST_CASE("ui world pointer: steady frame does not allocate")
{
    for (const bool is_held : {false, true})
    {
        CAPTURE(is_held);
        WorldPointerFixture fixture;
        const Entity slider = fixture.MakeSlider(fixture.MakeCanvas(Front()));
        fixture.MakeCanvasImage(Front({0.0f, 0.0f, 8.0f}));
        fixture.RunFrame();
        fixture.Move(400.0f);
        if (is_held)
        {
            fixture.Press(400.0f);
            fixture.Move(450.0f);
            CheckNear(slider.Read<Slider>().value, 7.5f);
        }
        fixture.RunFrame();
        fixture.RunFrame();
        fixture.RunFrame();
        REQUIRE(fixture.play_input.ui_pointer.hit == slider.GetGuid());
        const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
        fixture.RunFrame();
        CHECK(SDEngine::Tests::GetThreadAllocationCount() == before);
    }
}
