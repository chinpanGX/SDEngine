#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include <DirectXMath.h>
#include <doctest/doctest.h>
#include <imgui.h>

#include "Common/AllocationCounter.h"
#include "Common/TestGuid.h"
#include "Core/Input.h"
#include "Core/Math.h"
#include "EditorLink/GizmoController.h"
#include "EditorLink/Protocol/Messages.h"
#include "RenderPipeline/Camera.h"
#include "Scene/Hierarchy.h"
#include "Scene/LocalToWorld.h"
#include "Scene/MeshFilter.h"
#include "Scene/Scene.h"
#include "Scene/Transform.h"
#include "Scene/TransformSystem.h"

// FR-SV-05: 移動・回転・拡大ギズモの操作。描画なしの ImGui の文脈で ImGuizmo の Manipulate を動かし、マウスの位置と
// ボタンを与える。期待値は、マウスの光線と軸（移動、拡大）、平面（回転）の CPU の式（倍精度）で出す。
// カメラは (0, 0, -10) から +Z を見る（回転なし）。軸が視線と直角なら、ドラッグ中にギズモの大きさが変わらないので、
// 式はそのまま成り立つ。
// 注意: ImGui はマウスの位置を整数の画素に切り捨てて受ける（io.MousePos）ので、期待値の光線も切り捨てた画素を通す。
// ImGuizmo は、カメラが軸に直角な面（拡大縮小）や軸を含む面（回転の輪）の上にちょうど乗ると、つかめなくなる
// （光線が平面と平行になる）ので、テストのエンティティは、カメラの真正面から少しずらして置く。
namespace
{
    using SDEngine::AssetRef;
    using SDEngine::Bounds;
    using SDEngine::Float2;
    using SDEngine::Float3;
    using SDEngine::InputEvent;
    using SDEngine::InputEventType;
    using SDEngine::MouseButton;
    using SDEngine::EditorLink::Envelope;
    using SDEngine::EditorLink::GizmoController;
    using SDEngine::EditorLink::MakeEnvelope;
    using SDEngine::EditorLink::ReadMessage;
    using SDEngine::RenderPipeline::Camera;
    using SDEngine::Tests::TestGuid;

    constexpr uint32_t WIDTH = 640;
    constexpr uint32_t HEIGHT = 360;
    constexpr double TOLERANCE = 1e-5;
    constexpr double PI = 3.14159265358979323846;

    struct Vec3
    {
        double x = 0;
        double y = 0;
        double z = 0;
    };

    Vec3 operator+(const Vec3& a, const Vec3& b)
    {
        return {a.x + b.x, a.y + b.y, a.z + b.z};
    }
    Vec3 operator-(const Vec3& a, const Vec3& b)
    {
        return {a.x - b.x, a.y - b.y, a.z - b.z};
    }
    Vec3 operator*(const Vec3& a, double s)
    {
        return {a.x * s, a.y * s, a.z * s};
    }
    double Dot(const Vec3& a, const Vec3& b)
    {
        return a.x * b.x + a.y * b.y + a.z * b.z;
    }
    Vec3 Cross(const Vec3& a, const Vec3& b)
    {
        return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
    }
    double Length(const Vec3& a)
    {
        return std::sqrt(Dot(a, a));
    }
    Vec3 Normalize(const Vec3& a)
    {
        return a * (1.0 / Length(a));
    }
    Vec3 ToVec3(const Float3& v)
    {
        return {v.x, v.y, v.z};
    }
    Vec3 ToVec3(const SDEngine::Vector3& v)
    {
        return {v.x, v.y, v.z};
    }

    Camera MakeCamera(const Float3& position = {0, 0, -10})
    {
        Camera camera;
        camera.position = position;
        return camera;
    }

    struct Ray
    {
        Vec3 origin;
        Vec3 direction;
    };

    // 画素を通る光線（カメラは回転なし。+Z を向く）。ImGui は、マウスの位置を整数の画素に切り捨てて受ける。
    Ray RayThrough(const Camera& camera, const Float2& pixel)
    {
        const double aspect = static_cast<double>(WIDTH) / HEIGHT;
        const double tan_half = std::tan(static_cast<double>(camera.fov_y) * 0.5);
        const double ndc_x = std::floor(pixel.x) / static_cast<double>(WIDTH) * 2.0 - 1.0;
        const double ndc_y = 1.0 - std::floor(pixel.y) / static_cast<double>(HEIGHT) * 2.0;
        return {ToVec3(camera.position), Normalize({ndc_x * tan_half * aspect, ndc_y * tan_half, 1.0})};
    }

    Vec3 HitPlane(const Ray& ray, const Vec3& point, const Vec3& normal)
    {
        const double t = Dot(point - ray.origin, normal) / Dot(ray.direction, normal);
        return ray.origin + ray.direction * t;
    }

    // 移動の軸の式: 平面は、中心を通り、軸を含み、カメラに向く（法線は、中心へ向かう向きの、軸と直角な成分）。
    // ずれは、2 つの光線が平面に当たる点の差の、軸の成分。
    double AxisTranslation(const Camera& camera, const Vec3& center, const Vec3& axis, const Float2& from,
                           const Float2& to)
    {
        const Vec3 to_center = Normalize(center - ToVec3(camera.position));
        const Vec3 normal = Normalize(to_center - axis * Dot(axis, to_center));
        const Vec3 start = HitPlane(RayThrough(camera, from), center, normal);
        const Vec3 end = HitPlane(RayThrough(camera, to), center, normal);
        return Dot(axis, end - start);
    }

    // 世界の点の画素（カメラは回転なし）。
    Float2 Project(const Camera& camera, const Vec3& world)
    {
        const double aspect = static_cast<double>(WIDTH) / HEIGHT;
        const double tan_half = std::tan(static_cast<double>(camera.fov_y) * 0.5);
        const Vec3 view = world - ToVec3(camera.position);
        const double ndc_x = view.x / (view.z * tan_half * aspect);
        const double ndc_y = view.y / (view.z * tan_half);
        return {static_cast<float>((ndc_x * 0.5 + 0.5) * WIDTH), static_cast<float>((0.5 - ndc_y * 0.5) * HEIGHT)};
    }

    double Distance(const SDEngine::Vector3& a, const Vec3& b)
    {
        return Length(ToVec3(a) - b);
    }

    SDEngine::Quaternion AroundZ(double degrees)
    {
        const double half = degrees * PI / 360.0;
        return {0.0f, 0.0f, static_cast<float>(std::sin(half)), static_cast<float>(std::cos(half))};
    }

    SDEngine::Scene::Entity AddEntity(SDEngine::Scene::Scene& scene, uint32_t id, const SDEngine::Vector3& position,
                                      const SDEngine::Quaternion& rotation = {},
                                      const SDEngine::Vector3& scale = {1.0f, 1.0f, 1.0f})
    {
        auto entity = *scene.CreateEntity(TestGuid(id));
        entity.Add(
            SDEngine::Scene::Transform{.local_position = position, .local_rotation = rotation, .local_scale = scale});
        return entity;
    }

    SDEngine::Scene::Transform ReadTransform(SDEngine::Scene::Scene& scene, uint32_t id)
    {
        return scene.FindEntity(TestGuid(id))->Read<SDEngine::Scene::Transform>();
    }

    // 描画なしの ImGui の文脈とギズモ。Frame() は、システムが回ったあとに ImGui のフレームを 1 つ進める。
    struct Fixture
    {
        explicit Fixture(SDEngine::EditorLink::MeshBoundsFunction mesh_bounds = {})
            : context(ImGui::CreateContext()),
              gizmo([this](const Envelope& envelope) { this->sent.push_back(envelope); },
                    [this]() -> SDEngine::Scene::Scene& { return this->scene; }, std::move(mesh_bounds))
        {
            ImGui::SetCurrentContext(this->context);
            ImGuiIO& io = ImGui::GetIO();
            io.IniFilename = nullptr;
            io.LogFilename = nullptr;
            io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
            io.Fonts->AddFontDefault();
            io.DisplaySize = ImVec2(static_cast<float>(WIDTH), static_cast<float>(HEIGHT));
        }

        ~Fixture()
        {
            // ImGuizmo の状態は、プロセスで 1
            // つ。ドラッグの途中で終わったテストが、次のテストにドラッグを残さないように、
            // ボタンを離した扱いにして、ImGuizmo の側でも終わらせる。
            this->gizmo.HandleInput({.type = InputEventType::Reset});
            this->Frame();
            this->Frame();
            ImGui::SetCurrentContext(this->context);
            ImGui::DestroyContext(this->context);
            ImGui::SetCurrentContext(nullptr);
        }

        Fixture(const Fixture&) = delete;
        Fixture& operator=(const Fixture&) = delete;

        void Select(std::initializer_list<uint32_t> ids, std::optional<uint32_t> primary = std::nullopt)
        {
            std::vector<SDEngine::Guid> guids;
            for (const uint32_t id : ids)
            {
                guids.push_back(TestGuid(id));
            }
            this->gizmo.SetSelection(guids, primary ? std::optional<SDEngine::Guid>(TestGuid(*primary)) : std::nullopt);
        }

        void Tool(SDEngine::EditorLink::GizmoTool tool, SDEngine::EditorLink::GizmoSpace space = {},
                  SDEngine::EditorLink::GizmoPivot pivot = {})
        {
            this->gizmo.SetTool(tool, pivot, space);
        }

        void Frame()
        {
            ImGui::SetCurrentContext(this->context);
            SDEngine::Scene::UpdateTransforms(this->scene);
            ImGui::GetIO().DeltaTime = 1.0f / 60.0f;
            this->gizmo.BeforeFrame(WIDTH, HEIGHT);
            ImGui::NewFrame();
            this->gizmo.DrawGizmo(this->camera, WIDTH, HEIGHT);
            ImGui::EndFrame();
        }

        void MoveTo(const Float2& point)
        {
            this->gizmo.HandleInput(
                {.type = InputEventType::MouseMove, .x = point.x, .y = point.y, .ctrl = this->ctrl});
        }
        void Press(const Float2& point)
        {
            this->gizmo.HandleInput({.type = InputEventType::MouseDown,
                                     .button = MouseButton::Left,
                                     .x = point.x,
                                     .y = point.y,
                                     .ctrl = this->ctrl});
        }
        void Release(const Float2& point)
        {
            this->gizmo.HandleInput({.type = InputEventType::MouseUp,
                                     .button = MouseButton::Left,
                                     .x = point.x,
                                     .y = point.y,
                                     .ctrl = this->ctrl});
        }

        // SetViewOptions を、ランタイムの入口（HandleMessage）から渡して、スナップの刻みを決める。
        void SetSnap(float move, float rotate, float scale)
        {
            SDEngine::EditorLink::SetViewOptions options;
            options.snap = {.move = move, .rotate = rotate, .scale = scale};
            REQUIRE(this->gizmo.HandleMessage(MakeEnvelope(options), this->camera, WIDTH, HEIGHT));
        }

        // 点へ動かし、ボタンを押して、動かして、離す。各段階でフレームを進める（ImGui
        // は、位置とボタンを別のフレームで受ける）。
        void Drag(const Float2& from, const Float2& to, bool release = true, int32_t steps = 4)
        {
            this->MoveTo(from);
            this->Frame();
            this->Press(from);
            this->Frame();
            for (int32_t step = 1; step <= steps; ++step)
            {
                const float t = static_cast<float>(step) / static_cast<float>(steps);
                this->MoveTo({from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * t});
                this->Frame();
            }
            if (release)
            {
                this->Release(to);
                this->Frame();
                this->Frame();
            }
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

        ImGuiContext* context;
        SDEngine::Scene::Scene scene;
        std::vector<Envelope> sent;
        Camera camera = MakeCamera();
        // 以降の入力に付ける Ctrl の状態（実際のキーボードは使わない。入力の ctrl に載せる）。
        bool ctrl = false;
        GizmoController gizmo;
    };

    using SDEngine::EditorLink::GizmoSpace;
    using SDEngine::EditorLink::GizmoTool;
}

TEST_CASE("dragging the X axis of the move gizmo moves along X by the ray-plane formula (global, pivot)")
{
    Fixture fixture;
    AddEntity(fixture.scene, 1, {0, 0, 0});
    fixture.Select({1});
    fixture.Tool(GizmoTool::Move);
    fixture.Frame();

    const auto points = fixture.gizmo.GetScreenPoints(fixture.camera, WIDTH, HEIGHT);
    REQUIRE(points.visible);
    const Float2 start = points.axes[0];
    const Float2 end = {start.x + 60.0f, start.y};
    fixture.Drag(start, end);

    const double expected = AxisTranslation(fixture.camera, {0, 0, 0}, {1, 0, 0}, start, end);
    const auto transform = ReadTransform(fixture.scene, 1);
    CHECK(expected > 0.1);
    CHECK(Distance(transform.local_position, {expected, 0, 0}) <= TOLERANCE);
    // ほかのチャンネルは、そのまま。
    CHECK(transform.local_rotation == SDEngine::Quaternion{});
    CHECK(transform.local_scale == SDEngine::Vector3{1, 1, 1});
}

TEST_CASE("dragging the Y axis moves along Y, and the other axes do not change")
{
    Fixture fixture;
    AddEntity(fixture.scene, 1, {1, 0.5f, 0});
    fixture.Select({1});
    fixture.Tool(GizmoTool::Move);
    fixture.Frame();

    const auto points = fixture.gizmo.GetScreenPoints(fixture.camera, WIDTH, HEIGHT);
    const Float2 start = points.axes[1];
    const Float2 end = {start.x + 10.0f, start.y - 40.0f};
    fixture.Drag(start, end);

    const double expected = AxisTranslation(fixture.camera, {1, 0.5, 0}, {0, 1, 0}, start, end);
    const auto position = ReadTransform(fixture.scene, 1).local_position;
    CHECK(Distance(position, {1.0, 0.5 + expected, 0}) <= TOLERANCE);
}

TEST_CASE("local space moves along the rotated local X axis")
{
    Fixture fixture;
    AddEntity(fixture.scene, 1, {1, 0.5f, 0}, AroundZ(30.0));
    fixture.Select({1});
    fixture.Tool(GizmoTool::Move, GizmoSpace::Local);
    fixture.Frame();

    const auto points = fixture.gizmo.GetScreenPoints(fixture.camera, WIDTH, HEIGHT);
    const Float2 start = points.axes[0];
    const Float2 end = {start.x + 50.0f, start.y - 20.0f};
    fixture.Drag(start, end);

    const double cos30 = std::cos(30.0 * PI / 180.0);
    const double sin30 = std::sin(30.0 * PI / 180.0);
    const Vec3 axis = {cos30, sin30, 0};
    const double expected = AxisTranslation(fixture.camera, {1, 0.5, 0}, axis, start, end);
    CHECK(Distance(ReadTransform(fixture.scene, 1).local_position, Vec3{1, 0.5, 0} + axis * expected) <= TOLERANCE);
}

TEST_CASE("global space moves along the world X axis even when the entity is rotated")
{
    Fixture fixture;
    AddEntity(fixture.scene, 1, {0, 0, 0}, AroundZ(30.0));
    fixture.Select({1});
    fixture.Tool(GizmoTool::Move, GizmoSpace::Global);
    fixture.Frame();

    const Float2 start = fixture.gizmo.GetScreenPoints(fixture.camera, WIDTH, HEIGHT).axes[0];
    const Float2 end = {start.x + 40.0f, start.y};
    fixture.Drag(start, end);

    const double expected = AxisTranslation(fixture.camera, {0, 0, 0}, {1, 0, 0}, start, end);
    CHECK(Distance(ReadTransform(fixture.scene, 1).local_position, {expected, 0, 0}) <= TOLERANCE);
}

TEST_CASE("center pivot puts the gizmo at the selection box center and moves the entity by the same offset")
{
    // メッシュの箱の中心が、エンティティの位置から +X に 1。
    const auto mesh_bounds = [](const AssetRef&) -> std::optional<Bounds> {
        Bounds bounds;
        bounds.Expand(Float3{0.5f, -0.5f, -0.5f});
        bounds.Expand(Float3{1.5f, 0.5f, 0.5f});
        return bounds;
    };
    Fixture fixture(mesh_bounds);
    auto entity = AddEntity(fixture.scene, 1, {0, 0, 0});
    entity.Add(SDEngine::Scene::MeshFilter{.mesh = {.guid = TestGuid(500), .file_id = 1}});
    fixture.Select({1});
    fixture.Tool(GizmoTool::Move, GizmoSpace::Global, SDEngine::EditorLink::GizmoPivot::Center);
    fixture.Frame();

    const auto points = fixture.gizmo.GetScreenPoints(fixture.camera, WIDTH, HEIGHT);
    const Float2 center = Project(fixture.camera, {1, 0, 0});
    CHECK(std::abs(points.center.x - center.x) <= 1e-2f);
    CHECK(std::abs(points.center.y - center.y) <= 1e-2f);

    const Float2 start = points.axes[0];
    const Float2 end = {start.x + 40.0f, start.y};
    fixture.Drag(start, end);

    const double expected = AxisTranslation(fixture.camera, {1, 0, 0}, {1, 0, 0}, start, end);
    CHECK(Distance(ReadTransform(fixture.scene, 1).local_position, {expected, 0, 0}) <= TOLERANCE);
}

TEST_CASE("pivot uses the primary selection, and the first one when the primary is not a target")
{
    Fixture fixture;
    AddEntity(fixture.scene, 1, {-2, 0, 0});
    AddEntity(fixture.scene, 2, {2, 0, 0});
    fixture.Tool(GizmoTool::Move);

    fixture.Select({1, 2}, 2);
    fixture.Frame();
    auto points = fixture.gizmo.GetScreenPoints(fixture.camera, WIDTH, HEIGHT);
    CHECK(std::abs(points.center.x - Project(fixture.camera, {2, 0, 0}).x) <= 1e-2f);

    fixture.Select({1, 2});
    fixture.Frame();
    points = fixture.gizmo.GetScreenPoints(fixture.camera, WIDTH, HEIGHT);
    CHECK(std::abs(points.center.x - Project(fixture.camera, {-2, 0, 0}).x) <= 1e-2f);
}

TEST_CASE("a selected child of another selected entity is not moved twice")
{
    Fixture fixture;
    auto parent = AddEntity(fixture.scene, 1, {0, 0, 0});
    auto child = AddEntity(fixture.scene, 2, {0, 1, 0});
    REQUIRE(fixture.scene.SetParent(child, parent, 0).has_value());
    fixture.Select({1, 2}, 1);
    fixture.Tool(GizmoTool::Move);
    fixture.Frame();

    const Float2 start = fixture.gizmo.GetScreenPoints(fixture.camera, WIDTH, HEIGHT).axes[0];
    const Float2 end = {start.x + 60.0f, start.y};
    fixture.Drag(start, end);

    const double expected = AxisTranslation(fixture.camera, {0, 0, 0}, {1, 0, 0}, start, end);
    // 親のローカルは +expected、子のローカルは変わらない（ワールドで +expected だけ動く）。
    CHECK(Distance(ReadTransform(fixture.scene, 1).local_position, {expected, 0, 0}) <= TOLERANCE);
    CHECK(Distance(ReadTransform(fixture.scene, 2).local_position, {0, 1, 0}) <= TOLERANCE);
    SDEngine::Scene::UpdateTransforms(fixture.scene);
    const auto world = fixture.scene.FindEntity(TestGuid(2))->Read<SDEngine::Scene::LocalToWorld>().matrix;
    CHECK(std::abs(world.m[3][0] - expected) <= TOLERANCE);

    // begin のメッセージにも、親だけが入る。
    const auto begins = fixture.Sent<SDEngine::EditorLink::GizmoBegin>();
    REQUIRE(begins.size() == 1);
    CHECK(begins[0].entities.size() == 1);
    CHECK(begins[0].entities[0].guid == TestGuid(1).ToString());
}

TEST_CASE("a child with a rotated and scaled parent moves by the world offset and keeps its local rotation and scale")
{
    Fixture fixture;
    auto parent = AddEntity(fixture.scene, 1, {5, 0, 0}, AroundZ(90.0));
    parent.Get<SDEngine::Scene::Transform>().local_scale = {2, 2, 2};
    auto child = AddEntity(fixture.scene, 2, {1, 0, 0});
    REQUIRE(fixture.scene.SetParent(child, parent, 0).has_value());
    fixture.Select({2});
    fixture.Tool(GizmoTool::Move);
    fixture.Frame();

    // 子のワールドの位置は (5, 2, 0)。ワールドの X に動かす。
    const Float2 start = fixture.gizmo.GetScreenPoints(fixture.camera, WIDTH, HEIGHT).axes[0];
    const Float2 end = {start.x + 40.0f, start.y};
    fixture.Drag(start, end);

    const double expected = AxisTranslation(fixture.camera, {5, 2, 0}, {1, 0, 0}, start, end);
    SDEngine::Scene::UpdateTransforms(fixture.scene);
    const auto world = fixture.scene.FindEntity(TestGuid(2))->Read<SDEngine::Scene::LocalToWorld>().matrix;
    CHECK(std::abs(world.m[3][0] - (5.0 + expected)) <= 1e-4);
    CHECK(std::abs(world.m[3][1] - 2.0) <= 1e-4);
    const auto transform = ReadTransform(fixture.scene, 2);
    CHECK(transform.local_rotation == SDEngine::Quaternion{});
    CHECK(transform.local_scale == SDEngine::Vector3{1, 1, 1});
}

TEST_CASE("a drag sends Begin, one Update per frame with absolute local values, and End")
{
    Fixture fixture;
    AddEntity(fixture.scene, 1, {1, 2, 3});
    fixture.Select({1});
    fixture.Tool(GizmoTool::Move);
    fixture.Frame();
    REQUIRE(fixture.sent.empty());

    const Float2 start = fixture.gizmo.GetScreenPoints(fixture.camera, WIDTH, HEIGHT).axes[0];
    fixture.Drag(start, {start.x + 60.0f, start.y}, false);
    CHECK(fixture.gizmo.IsDragging());
    const size_t frames_during_drag = 4;

    const auto begins = fixture.Sent<SDEngine::EditorLink::GizmoBegin>();
    REQUIRE(begins.size() == 1);
    CHECK(begins[0].session == 1);
    CHECK(begins[0].tool == GizmoTool::Move);
    CHECK(begins[0].space == GizmoSpace::Global);
    REQUIRE(begins[0].entities.size() == 1);
    CHECK(begins[0].entities[0].local_position == SDEngine::Vector3{1, 2, 3});

    const auto updates = fixture.Sent<SDEngine::EditorLink::GizmoUpdate>();
    CHECK(updates.size() >= 1);
    CHECK(updates.size() <= frames_during_drag);
    for (const auto& update : updates)
    {
        CHECK(update.session == 1);
        REQUIRE(update.entities.size() == 1);
        CHECK(update.entities[0].local_position.y == doctest::Approx(2.0f).epsilon(1e-6));
        CHECK(update.entities[0].local_position.z == doctest::Approx(3.0f).epsilon(1e-6));
    }
    CHECK(fixture.Sent<SDEngine::EditorLink::GizmoEnd>().empty());

    fixture.Release({start.x + 60.0f, start.y});
    fixture.Frame();
    fixture.Frame();
    CHECK_FALSE(fixture.gizmo.IsDragging());
    const auto ends = fixture.Sent<SDEngine::EditorLink::GizmoEnd>();
    REQUIRE(ends.size() == 1);
    CHECK(ends[0].session == 1);
    const auto final_transform = ReadTransform(fixture.scene, 1);
    CHECK(ends[0].entities[0].local_position == final_transform.local_position);
    CHECK(fixture.Sent<SDEngine::EditorLink::GizmoCancel>().empty());

    // 次のドラッグは、番号が 1 つ増える。
    fixture.sent.clear();
    const Float2 next_start = fixture.gizmo.GetScreenPoints(fixture.camera, WIDTH, HEIGHT).axes[0];
    fixture.Drag(next_start, {next_start.x + 20.0f, next_start.y});
    const auto next_begins = fixture.Sent<SDEngine::EditorLink::GizmoBegin>();
    REQUIRE(next_begins.size() == 1);
    CHECK(next_begins[0].session == 2);
}

TEST_CASE("escape during a drag restores the begin values and sends Cancel")
{
    Fixture fixture;
    AddEntity(fixture.scene, 1, {1, 2, 3});
    fixture.Select({1});
    fixture.Tool(GizmoTool::Move);
    fixture.Frame();

    const Float2 start = fixture.gizmo.GetScreenPoints(fixture.camera, WIDTH, HEIGHT).axes[0];
    fixture.Drag(start, {start.x + 60.0f, start.y}, false);
    REQUIRE(fixture.gizmo.IsDragging());
    CHECK(ReadTransform(fixture.scene, 1).local_position.x > 1.1f);

    fixture.gizmo.HandleInput({.type = InputEventType::KeyDown, .key = 0x1B});
    fixture.Frame();

    CHECK_FALSE(fixture.gizmo.IsDragging());
    CHECK(ReadTransform(fixture.scene, 1).local_position == SDEngine::Vector3{1, 2, 3});
    CHECK(fixture.Sent<SDEngine::EditorLink::GizmoCancel>().size() == 1);
    CHECK(fixture.Sent<SDEngine::EditorLink::GizmoEnd>().empty());

    // 押したままのボタンを離しても、何も起きない。そのあとのドラッグは、新しい番号で始まる。
    const size_t sent_before = fixture.sent.size();
    fixture.Release({start.x + 60.0f, start.y});
    fixture.Frame();
    fixture.Frame();
    CHECK(fixture.sent.size() == sent_before);
    CHECK(ReadTransform(fixture.scene, 1).local_position == SDEngine::Vector3{1, 2, 3});

    const Float2 again = fixture.gizmo.GetScreenPoints(fixture.camera, WIDTH, HEIGHT).axes[0];
    fixture.Drag(again, {again.x + 30.0f, again.y});
    const auto begins = fixture.Sent<SDEngine::EditorLink::GizmoBegin>();
    REQUIRE(begins.size() == 2);
    CHECK(begins[1].session == 2);
}

TEST_CASE("losing focus (Reset) or changing the tool during a drag cancels it")
{
    Fixture fixture;
    AddEntity(fixture.scene, 1, {0, 0, 0});
    fixture.Select({1});
    fixture.Tool(GizmoTool::Move);
    fixture.Frame();

    const Float2 start = fixture.gizmo.GetScreenPoints(fixture.camera, WIDTH, HEIGHT).axes[0];
    fixture.Drag(start, {start.x + 60.0f, start.y}, false);
    REQUIRE(fixture.gizmo.IsDragging());
    fixture.gizmo.HandleInput({.type = InputEventType::Reset});
    fixture.Frame();
    CHECK_FALSE(fixture.gizmo.IsDragging());
    CHECK(ReadTransform(fixture.scene, 1).local_position == SDEngine::Vector3{0, 0, 0});

    fixture.Frame();
    const Float2 second = fixture.gizmo.GetScreenPoints(fixture.camera, WIDTH, HEIGHT).axes[0];
    fixture.Drag(second, {second.x + 60.0f, second.y}, false);
    REQUIRE(fixture.gizmo.IsDragging());
    fixture.Tool(GizmoTool::Rotate);
    fixture.Frame();
    CHECK_FALSE(fixture.gizmo.IsDragging());
    CHECK(ReadTransform(fixture.scene, 1).local_position == SDEngine::Vector3{0, 0, 0});
    CHECK(fixture.Sent<SDEngine::EditorLink::GizmoCancel>().size() == 2);
}

TEST_CASE("the rotate gizmo rotates around the local ring axis by the angle between the rays, and changes nothing else")
{
    // 輪の平面が、カメラに真正面を向かないように、X の周りに 20
    // 度傾ける（真正面だと、輪の手前の半分の判定が、浮動小数点の 誤差で外れる）。Local
    // のとき、輪の軸はエンティティの軸。
    const double tilt = 20.0 * PI / 180.0;
    const double half = tilt * 0.5;
    Fixture fixture;
    AddEntity(fixture.scene, 1, {0, 0, 0},
              {static_cast<float>(std::sin(half)), 0.0f, 0.0f, static_cast<float>(std::cos(half))});
    fixture.Select({1});
    fixture.Tool(GizmoTool::Rotate, GizmoSpace::Local);
    fixture.Frame();

    // ローカルの X 軸、Y 軸、Z 軸（世界）。Z の輪は、X と Y の張る平面の上の、半径がギズモの大きさの 1.2 倍の円。
    const Vec3 axis_x = {1, 0, 0};
    const Vec3 axis_y = {0, std::cos(tilt), std::sin(tilt)};
    const Vec3 axis_z = {0, -std::sin(tilt), std::cos(tilt)};
    const double ring = 1.2 * GizmoController::ComputeScreenFactor(fixture.camera, WIDTH, HEIGHT, {0, 0, 0});
    // 手前の半分（ローカルの Y が負の側。カメラに近い）の円の上の点から、反時計回りに 40 度。
    const auto point_on_ring = [&](double degrees) {
        const double radians = degrees * PI / 180.0;
        return Project(fixture.camera, axis_x * (ring * std::cos(radians)) + axis_y * (ring * std::sin(radians)));
    };
    // 実際のマウスは整数のピクセルなので、位置を丸めた値で、操作と CPU の式の両方を出す。
    const auto round_point = [](Float2 point) { return Float2{std::round(point.x), std::round(point.y)}; };
    const Float2 start = round_point(point_on_ring(-70.0));
    const Float2 end = round_point(point_on_ring(-30.0));
    fixture.Drag(start, end);

    // 輪の平面に当たる 2 つの光線の、中心から見た向きの角度（軸 z の周りの、符号つきの角度）。
    const Vec3 hit_start = HitPlane(RayThrough(fixture.camera, start), {0, 0, 0}, axis_z);
    const Vec3 hit_end = HitPlane(RayThrough(fixture.camera, end), {0, 0, 0}, axis_z);
    const double angle = std::atan2(Dot(axis_z, Cross(hit_start, hit_end)), Dot(hit_start, hit_end));
    CHECK(std::abs(angle) > 0.5);

    // 回転は、ローカルの Z 軸の周りだけ（エンティティの傾きは、そのまま先に効く）。傾きの逆を掛けて、Z
    // の周りの回転を取り出す。 ImGui は、マウスの位置を内部で丸めるので、角度は CPU の式と 0.02 rad（約 1
    // 度）以内で合わせる。
    const auto transform = ReadTransform(fixture.scene, 1);
    const DirectX::XMVECTOR actual_q = DirectX::XMVectorSet(transform.local_rotation.x, transform.local_rotation.y,
                                                            transform.local_rotation.z, transform.local_rotation.w);
    const DirectX::XMVECTOR tilt_q =
        DirectX::XMQuaternionRotationAxis(DirectX::XMVectorSet(1, 0, 0, 0), static_cast<float>(tilt));
    DirectX::XMVECTOR about_z = DirectX::XMQuaternionMultiply(DirectX::XMQuaternionInverse(tilt_q), actual_q);
    if (DirectX::XMVectorGetW(about_z) < 0.0f)
    {
        about_z = DirectX::XMVectorNegate(about_z);
    }
    CHECK(std::abs(DirectX::XMVectorGetX(about_z)) <= 1e-5);
    CHECK(std::abs(DirectX::XMVectorGetY(about_z)) <= 1e-5);
    const double actual_angle = 2.0 * std::asin(static_cast<double>(DirectX::XMVectorGetZ(about_z)));
    CHECK(std::abs(actual_angle - angle) <= 0.02); // 回転は 0.02 rad 以内（D-EDT-34）
    CHECK(transform.local_position == SDEngine::Vector3{0, 0, 0});
    CHECK(transform.local_scale == SDEngine::Vector3{1, 1, 1});
}

TEST_CASE("the scale gizmo scales along the dragged local axis by the ratio, and changes nothing else")
{
    Fixture fixture;
    AddEntity(fixture.scene, 1, {1, 0.5f, 0});
    fixture.Select({1});
    fixture.Tool(GizmoTool::Scale, GizmoSpace::Local);
    fixture.Frame();

    // 実際のマウスは整数のピクセルなので、位置を丸めた値で、操作と CPU の式の両方を出す。
    const Float2 axis_point = fixture.gizmo.GetScreenPoints(fixture.camera, WIDTH, HEIGHT).axes[0];
    const Float2 start = {std::round(axis_point.x), std::round(axis_point.y)};
    const Float2 end = {start.x + 40.0f, start.y};
    fixture.Drag(start, end);

    // 比 = 中心から掴んだ点までの距離に対する、動かしたあとの距離。ImGuizmo
    // の拡大縮小の平面は、中心を通り、法線が（ローカルの）Y の 平面（X 軸のとき）。
    const Vec3 plane_normal = {0, 1, 0};
    const Vec3 hit_start = HitPlane(RayThrough(fixture.camera, start), {1, 0.5, 0}, plane_normal);
    const Vec3 hit_end = HitPlane(RayThrough(fixture.camera, end), {1, 0.5, 0}, plane_normal);
    const double ratio = (hit_end.x - 1.0) / (hit_start.x - 1.0);
    const auto transform = ReadTransform(fixture.scene, 1);
    CHECK(ratio > 1.1);
    CHECK(std::abs(transform.local_scale.x - ratio) <= 1e-5);
    CHECK(std::abs(transform.local_scale.y - 1.0) <= 1e-6);
    CHECK(std::abs(transform.local_scale.z - 1.0) <= 1e-6);
    CHECK(transform.local_position == SDEngine::Vector3{1, 0.5f, 0});
    CHECK(transform.local_rotation == SDEngine::Quaternion{});
}

TEST_CASE("the Hand tool and an empty selection show no gizmo and send nothing")
{
    Fixture fixture;
    AddEntity(fixture.scene, 1, {0, 0, 0});
    fixture.Tool(GizmoTool::Hand);
    fixture.Select({1});
    fixture.Frame();
    CHECK_FALSE(fixture.gizmo.GetScreenPoints(fixture.camera, WIDTH, HEIGHT).visible);

    fixture.Tool(GizmoTool::Move);
    fixture.Select({});
    fixture.Frame();
    CHECK_FALSE(fixture.gizmo.GetScreenPoints(fixture.camera, WIDTH, HEIGHT).visible);

    // 選択が Scene に無い GUID だけのときも、出ない。
    fixture.Select({99});
    fixture.Frame();
    CHECK_FALSE(fixture.gizmo.GetScreenPoints(fixture.camera, WIDTH, HEIGHT).visible);
    CHECK(fixture.sent.empty());
}

TEST_CASE("SetTool and SetSelection messages set the state, and QueryGizmo answers with the screen points")
{
    Fixture fixture;
    AddEntity(fixture.scene, 1, {1, 0, 0});
    fixture.Frame();

    SDEngine::EditorLink::SetSelection selection;
    selection.ids = {TestGuid(1).ToString()};
    selection.primary = TestGuid(1).ToString();
    CHECK(fixture.gizmo.HandleMessage(MakeEnvelope(selection), fixture.camera, WIDTH, HEIGHT));
    SDEngine::EditorLink::SetTool tool;
    tool.tool = GizmoTool::Scale;
    tool.space = GizmoSpace::Local;
    CHECK(fixture.gizmo.HandleMessage(MakeEnvelope(tool), fixture.camera, WIDTH, HEIGHT));
    CHECK_FALSE(
        fixture.gizmo.HandleMessage(MakeEnvelope(SDEngine::EditorLink::Heartbeat{}), fixture.camera, WIDTH, HEIGHT));

    Envelope query = MakeEnvelope(SDEngine::EditorLink::QueryGizmo{});
    query.corr = 77;
    CHECK(fixture.gizmo.HandleMessage(query, fixture.camera, WIDTH, HEIGHT));
    REQUIRE(fixture.sent.size() == 1);
    CHECK(fixture.sent[0].type == SDEngine::EditorLink::QueryGizmoResult::TYPE_NAME);
    CHECK(fixture.sent[0].corr == 77);
    const auto result = *ReadMessage<SDEngine::EditorLink::QueryGizmoResult>(fixture.sent[0]);
    CHECK(result.visible);
    const Float2 center = Project(fixture.camera, {1, 0, 0});
    CHECK(std::abs(result.center.x - center.x) <= 1e-2f);
    CHECK(std::abs(result.center.y - center.y) <= 1e-2f);
    // X の軸は、中心の右、Y の軸は上。
    CHECK(result.x_axis.x > result.center.x + 5.0f);
    CHECK(std::abs(result.x_axis.y - result.center.y) <= 1.0f);
    CHECK(result.y_axis.y < result.center.y - 5.0f);

    // 選択を空にすると、visible は false。
    selection.ids = {};
    selection.primary = "";
    CHECK(fixture.gizmo.HandleMessage(MakeEnvelope(selection), fixture.camera, WIDTH, HEIGHT));
    fixture.sent.clear();
    CHECK(fixture.gizmo.HandleMessage(query, fixture.camera, WIDTH, HEIGHT));
    CHECK_FALSE(ReadMessage<SDEngine::EditorLink::QueryGizmoResult>(fixture.sent[0])->visible);
}

TEST_CASE("a press on a gizmo handle is not given to picking, and a press elsewhere is")
{
    Fixture fixture;
    AddEntity(fixture.scene, 1, {0, 0, 0});
    fixture.Select({1});
    fixture.Tool(GizmoTool::Move);
    fixture.Frame();

    const Float2 axis = fixture.gizmo.GetScreenPoints(fixture.camera, WIDTH, HEIGHT).axes[0];
    const Float2 far_away = {60.0f, 40.0f};
    CHECK(fixture.gizmo.IsOverHandle(fixture.camera, WIDTH, HEIGHT, axis.x, axis.y));
    CHECK_FALSE(fixture.gizmo.IsOverHandle(fixture.camera, WIDTH, HEIGHT, far_away.x, far_away.y));

    const InputEvent down_on = {
        .type = InputEventType::MouseDown, .button = MouseButton::Left, .x = axis.x, .y = axis.y};
    const InputEvent up_on = {.type = InputEventType::MouseUp, .button = MouseButton::Left, .x = axis.x, .y = axis.y};
    CHECK(fixture.gizmo.ConsumesForPicking(down_on, fixture.camera, WIDTH, HEIGHT));
    CHECK(fixture.gizmo.ConsumesForPicking(up_on, fixture.camera, WIDTH, HEIGHT));
    // 離したあとは、また、ほかの所のクリックを渡す。
    const InputEvent down_off = {
        .type = InputEventType::MouseDown, .button = MouseButton::Left, .x = far_away.x, .y = far_away.y};
    const InputEvent up_off = {
        .type = InputEventType::MouseUp, .button = MouseButton::Left, .x = far_away.x, .y = far_away.y};
    CHECK_FALSE(fixture.gizmo.ConsumesForPicking(down_off, fixture.camera, WIDTH, HEIGHT));
    CHECK_FALSE(fixture.gizmo.ConsumesForPicking(up_off, fixture.camera, WIDTH, HEIGHT));

    // Alt を押した左ボタンは、カメラの回転。ギズモの上でも渡す。右ボタンも渡す。
    InputEvent alt_down = down_on;
    alt_down.alt = true;
    CHECK_FALSE(fixture.gizmo.ConsumesForPicking(alt_down, fixture.camera, WIDTH, HEIGHT));
    InputEvent right_down = down_on;
    right_down.button = MouseButton::Right;
    CHECK_FALSE(fixture.gizmo.ConsumesForPicking(right_down, fixture.camera, WIDTH, HEIGHT));

    // ツールが Hand のときは、ギズモが無いので、渡す。
    fixture.Tool(GizmoTool::Hand);
    fixture.Frame();
    CHECK_FALSE(fixture.gizmo.ConsumesForPicking(down_on, fixture.camera, WIDTH, HEIGHT));
}

TEST_CASE("an Alt press on the gizmo does not start a drag")
{
    Fixture fixture;
    AddEntity(fixture.scene, 1, {0, 0, 0});
    fixture.Select({1});
    fixture.Tool(GizmoTool::Move);
    fixture.Frame();

    const Float2 axis = fixture.gizmo.GetScreenPoints(fixture.camera, WIDTH, HEIGHT).axes[0];
    fixture.MoveTo(axis);
    fixture.Frame();
    fixture.gizmo.HandleInput(
        {.type = InputEventType::MouseDown, .button = MouseButton::Left, .x = axis.x, .y = axis.y, .alt = true});
    fixture.Frame();
    fixture.MoveTo({axis.x + 50.0f, axis.y});
    fixture.Frame();
    CHECK_FALSE(fixture.gizmo.IsDragging());
    CHECK(ReadTransform(fixture.scene, 1).local_position == SDEngine::Vector3{0, 0, 0});
}

TEST_CASE("idle gizmo frames (no drag) do not allocate")
{
    Fixture fixture;
    AddEntity(fixture.scene, 1, {0, 0, 0});
    AddEntity(fixture.scene, 2, {1, 0, 0});
    fixture.Select({1, 2}, 1);
    fixture.Tool(GizmoTool::Move);
    for (int32_t warm = 0; warm < 8; ++warm)
    {
        fixture.MoveTo({100.0f + static_cast<float>(warm), 100.0f});
        fixture.Frame();
    }

    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    for (int32_t frame = 0; frame < 30; ++frame)
    {
        fixture.gizmo.HandleInput(
            {.type = InputEventType::MouseMove, .x = 120.0f, .y = 100.0f + static_cast<float>(frame)});
        fixture.gizmo.BeforeFrame(WIDTH, HEIGHT);
        ImGui::NewFrame();
        fixture.gizmo.DrawGizmo(fixture.camera, WIDTH, HEIGHT);
        ImGui::EndFrame();
    }
    CHECK(SDEngine::Tests::GetThreadAllocationCount() == before);
}

// FR-PLC-04: グリッドスナップ。Ctrl を押しながらのドラッグで、ImGuizmo の snap に今のツールの刻みを渡す。
// 判定は、動いた量（GizmoEnd の値 − GizmoBegin の値）が刻みの倍数かで行う（ImGuizmo のスナップは、ドラッグを始めた
// 位置からの動いた量をそろえる。値そのものは丸めない）。
namespace
{
    // 値が刻みの倍数からどれだけ外れているか（刻みに対する割合。0 なら倍数）。
    double OffMultiple(double value, double step)
    {
        const double ratio = value / step;
        return std::abs(ratio - std::round(ratio));
    }

    // 移動ギズモの X 軸を、刻みの倍数にならない量だけ動かす。動いた量を返す。
    double DragMoveX(Fixture& fixture, bool ctrl, double& raw_expected)
    {
        AddEntity(fixture.scene, 1, {0.1f, 0, 0});
        fixture.Select({1});
        fixture.Tool(GizmoTool::Move);
        fixture.SetSnap(0.25f, 15.0f, 0.1f);
        fixture.Frame();

        const auto points = fixture.gizmo.GetScreenPoints(fixture.camera, WIDTH, HEIGHT);
        REQUIRE(points.visible);
        const Float2 start = points.axes[0];
        const Float2 end = {start.x + 37.0f, start.y};
        fixture.ctrl = ctrl;
        fixture.Drag(start, end);
        raw_expected = AxisTranslation(fixture.camera, {0.1, 0, 0}, {1, 0, 0}, start, end);
        return static_cast<double>(ReadTransform(fixture.scene, 1).local_position.x) - 0.1;
    }
}

TEST_CASE("dragging the move gizmo with Ctrl moves the position by a multiple of the step")
{
    Fixture fixture;
    double raw = 0.0;
    const double moved = DragMoveX(fixture, true, raw);

    // 刻みにそろえない量（raw）は倍数ではない。そろえた結果は倍数で、0 ではない。
    CHECK(OffMultiple(raw, 0.25) > 0.05);
    CHECK(OffMultiple(moved, 0.25) < 1e-5);
    CHECK(moved != 0.0);
    // 近い倍数に寄る（半分の刻みより遠くへは行かない）。
    CHECK(std::abs(moved - raw) <= 0.125 + 1e-5);
    // GizmoEnd の値 − GizmoBegin の値も、同じ倍数。
    const auto begins = fixture.Sent<SDEngine::EditorLink::GizmoBegin>();
    const auto ends = fixture.Sent<SDEngine::EditorLink::GizmoEnd>();
    REQUIRE(begins.size() == 1);
    REQUIRE(ends.size() == 1);
    const double reported = static_cast<double>(ends[0].entities[0].local_position.x) -
                            static_cast<double>(begins[0].entities[0].local_position.x);
    CHECK(OffMultiple(reported, 0.25) < 1e-5);
}

TEST_CASE("dragging the move gizmo without Ctrl does not snap")
{
    Fixture fixture;
    double raw = 0.0;
    const double moved = DragMoveX(fixture, false, raw);

    CHECK(std::abs(moved - raw) <= TOLERANCE);
    CHECK(OffMultiple(moved, 0.25) > 0.05);
}

TEST_CASE("the move step from SetViewOptions is used")
{
    Fixture fixture;
    AddEntity(fixture.scene, 1, {0.1f, 0, 0});
    fixture.Select({1});
    fixture.Tool(GizmoTool::Move);
    fixture.SetSnap(1.0f, 15.0f, 0.1f);
    fixture.Frame();

    const Float2 start = fixture.gizmo.GetScreenPoints(fixture.camera, WIDTH, HEIGHT).axes[0];
    fixture.ctrl = true;
    fixture.Drag(start, {start.x + 90.0f, start.y});

    const double moved = static_cast<double>(ReadTransform(fixture.scene, 1).local_position.x) - 0.1;
    CHECK(OffMultiple(moved, 1.0) < 1e-5);
    CHECK(moved >= 1.0 - 1e-5);
}

TEST_CASE("dragging the rotate gizmo with Ctrl rotates by a multiple of the step, and without Ctrl does not")
{
    const double tilt = 20.0 * PI / 180.0;
    const double half = tilt * 0.5;
    for (const bool ctrl : {true, false})
    {
        CAPTURE(ctrl);
        Fixture fixture;
        AddEntity(fixture.scene, 1, {0, 0, 0},
                  {static_cast<float>(std::sin(half)), 0.0f, 0.0f, static_cast<float>(std::cos(half))});
        fixture.Select({1});
        fixture.Tool(GizmoTool::Rotate, GizmoSpace::Local);
        fixture.SetSnap(0.25f, 15.0f, 0.1f);
        fixture.Frame();

        const Vec3 axis_x = {1, 0, 0};
        const Vec3 axis_y = {0, std::cos(tilt), std::sin(tilt)};
        const double ring = 1.2 * GizmoController::ComputeScreenFactor(fixture.camera, WIDTH, HEIGHT, {0, 0, 0});
        const auto point_on_ring = [&](double degrees) {
            const double radians = degrees * PI / 180.0;
            return Project(fixture.camera, axis_x * (ring * std::cos(radians)) + axis_y * (ring * std::sin(radians)));
        };
        // 43 度ぶん（15 度の倍数ではない）。
        fixture.ctrl = ctrl;
        fixture.Drag(point_on_ring(-70.0), point_on_ring(-27.0));

        // ローカルの Z 軸の周りの回転の角度（エンティティの傾きの逆を掛けて取り出す）。
        const auto transform = ReadTransform(fixture.scene, 1);
        const DirectX::XMVECTOR actual_q = DirectX::XMVectorSet(transform.local_rotation.x, transform.local_rotation.y,
                                                                transform.local_rotation.z, transform.local_rotation.w);
        const DirectX::XMVECTOR tilt_q =
            DirectX::XMQuaternionRotationAxis(DirectX::XMVectorSet(1, 0, 0, 0), static_cast<float>(tilt));
        DirectX::XMVECTOR about_z = DirectX::XMQuaternionMultiply(DirectX::XMQuaternionInverse(tilt_q), actual_q);
        if (DirectX::XMVectorGetW(about_z) < 0.0f)
        {
            about_z = DirectX::XMVectorNegate(about_z);
        }
        const double degrees = 2.0 * std::asin(static_cast<double>(DirectX::XMVectorGetZ(about_z))) * 180.0 / PI;
        CHECK(std::abs(degrees) > 5.0);
        if (ctrl)
        {
            CHECK(OffMultiple(degrees, 15.0) < 1e-3);
        }
        else
        {
            CHECK(OffMultiple(degrees, 15.0) > 0.02);
        }
    }
}

TEST_CASE("dragging the scale gizmo with Ctrl scales by a multiple of the step, and without Ctrl does not")
{
    for (const bool ctrl : {true, false})
    {
        CAPTURE(ctrl);
        Fixture fixture;
        AddEntity(fixture.scene, 1, {1, 0.5f, 0});
        fixture.Select({1});
        fixture.Tool(GizmoTool::Scale, GizmoSpace::Local);
        fixture.SetSnap(0.25f, 15.0f, 0.1f);
        fixture.Frame();

        const Float2 start = fixture.gizmo.GetScreenPoints(fixture.camera, WIDTH, HEIGHT).axes[0];
        fixture.ctrl = ctrl;
        fixture.Drag(start, {start.x + 43.0f, start.y});

        const auto transform = ReadTransform(fixture.scene, 1);
        // 動いた量 = 拡大の値 − 始めの値（1）。
        const double moved = static_cast<double>(transform.local_scale.x) - 1.0;
        CHECK(moved > 0.05);
        if (ctrl)
        {
            CHECK(OffMultiple(moved, 0.1) < 1e-4);
            // ほかの軸は、そのまま。
            CHECK(std::abs(transform.local_scale.y - 1.0) <= 1e-5);
            CHECK(std::abs(transform.local_scale.z - 1.0) <= 1e-5);
        }
        else
        {
            CHECK(OffMultiple(moved, 0.1) > 0.02);
        }
    }
}

TEST_CASE("dragging the scale gizmo with Ctrl from a start scale other than 1 snaps the ratio to the step")
{
    // ImGuizmo は、始めの拡大に対する倍率を刻みの倍数にそろえる。始めが 1.5 なら、動いた量は 1.5 * 0.1 * n。
    constexpr double START_SCALE = 1.5;
    for (const bool ctrl : {true, false})
    {
        CAPTURE(ctrl);
        Fixture fixture;
        AddEntity(fixture.scene, 1, {1, 0.5f, 0}, {}, {static_cast<float>(START_SCALE), 1.0f, 1.0f});
        fixture.Select({1});
        fixture.Tool(GizmoTool::Scale, GizmoSpace::Local);
        fixture.SetSnap(0.25f, 15.0f, 0.1f);
        fixture.Frame();

        const Float2 start = fixture.gizmo.GetScreenPoints(fixture.camera, WIDTH, HEIGHT).axes[0];
        fixture.ctrl = ctrl;
        fixture.Drag(start, {start.x + 43.0f, start.y});

        const auto transform = ReadTransform(fixture.scene, 1);
        const double ratio = static_cast<double>(transform.local_scale.x) / START_SCALE;
        CHECK(std::abs(ratio - 1.0) > 0.05);
        if (ctrl)
        {
            CHECK(OffMultiple(ratio, 0.1) < 1e-4);
        }
        else
        {
            CHECK(OffMultiple(ratio, 0.1) > 0.02);
        }
    }
}

TEST_CASE("releasing Ctrl during a drag stops the snap")
{
    Fixture fixture;
    AddEntity(fixture.scene, 1, {0.1f, 0, 0});
    fixture.Select({1});
    fixture.Tool(GizmoTool::Move);
    fixture.SetSnap(0.25f, 15.0f, 0.1f);
    fixture.Frame();

    const Float2 start = fixture.gizmo.GetScreenPoints(fixture.camera, WIDTH, HEIGHT).axes[0];
    fixture.ctrl = true;
    fixture.Drag(start, {start.x + 37.0f, start.y}, /*release=*/false);
    const double snapped = static_cast<double>(ReadTransform(fixture.scene, 1).local_position.x) - 0.1;
    CHECK(OffMultiple(snapped, 0.25) < 1e-5);

    // Ctrl を離して、少し動かす（マウスの動きに Ctrl の状態が載る）。
    fixture.ctrl = false;
    const Float2 end = {start.x + 41.0f, start.y};
    fixture.MoveTo(end);
    fixture.Frame();
    fixture.Release(end);
    fixture.Frame();
    fixture.Frame();
    const double moved = static_cast<double>(ReadTransform(fixture.scene, 1).local_position.x) - 0.1;
    CHECK(std::abs(moved - AxisTranslation(fixture.camera, {0.1, 0, 0}, {1, 0, 0}, start, end)) <= TOLERANCE);
}
