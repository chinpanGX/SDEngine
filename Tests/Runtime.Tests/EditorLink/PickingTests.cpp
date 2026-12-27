#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "Common/TestGuid.h"
#include "EditorLink/Picking.h"
#include "EditorLink/ViewCameraService.h"
#include "RenderPipeline/Camera.h"

// クリック選択。左クリックと PickAt を ID バッファの読み戻しの頼みにし、番号を GUID に直して Picked と
// PickAtResult で送る。GPU は使わない（番号は、テストが Complete に直接渡す）。
namespace
{
    using SDEngine::InputEvent;
    using SDEngine::InputEventType;
    using SDEngine::MouseButton;
    using SDEngine::EditorLink::Envelope;
    using SDEngine::EditorLink::MakeEnvelope;
    using SDEngine::EditorLink::PickAt;
    using SDEngine::EditorLink::PickAtResult;
    using SDEngine::EditorLink::Picked;
    using SDEngine::EditorLink::Picking;
    using SDEngine::EditorLink::PickMode;
    using SDEngine::EditorLink::PickRequestKind;
    using SDEngine::EditorLink::ReadMessage;
    using SDEngine::Tests::TestGuid;

    constexpr uint32_t ENTITY_SEVEN = 7;
    constexpr uint64_t SCENE_ID = 5;

    struct Fixture
    {
        Fixture()
            : picking([this](const Envelope& envelope) { this->sent.push_back(envelope); },
                      [](uint64_t scene_id, uint32_t index) -> std::optional<SDEngine::Guid> {
                          // 今のシーン（SCENE_ID）の 7 だけが生きているエンティティ。ほかは、削除済み（古い画素）。
                          // 別のシーンで描いた番号は、同じ 7 でも別のエンティティなので引かない。
                          return scene_id == SCENE_ID && index == ENTITY_SEVEN
                                     ? std::optional<SDEngine::Guid>(TestGuid(7))
                                     : std::nullopt;
                      })
        {
        }

        void Click(float x, float y, bool ctrl = false, bool shift = false)
        {
            this->picking.HandleInput({.type = InputEventType::MouseDown,
                                       .button = MouseButton::Left,
                                       .x = x,
                                       .y = y,
                                       .ctrl = ctrl,
                                       .shift = shift});
            this->picking.HandleInput({.type = InputEventType::MouseUp,
                                       .button = MouseButton::Left,
                                       .x = x,
                                       .y = y,
                                       .ctrl = ctrl,
                                       .shift = shift});
        }

        void SendPickAt(int32_t x, int32_t y, int64_t corr, PickMode mode = PickMode::Entity, int32_t view_id = 0)
        {
            Envelope request = MakeEnvelope(PickAt{.view_id = view_id, .x = x, .y = y, .mode = mode});
            request.corr = corr;
            REQUIRE(this->picking.HandleMessage(request));
        }

        std::vector<Envelope> sent;
        Picking picking;
    };

    InputEvent Mouse(InputEventType type, MouseButton button, float x, float y, bool alt = false)
    {
        return {.type = type, .button = button, .x = x, .y = y, .alt = alt};
    }
}

TEST_CASE("a click is answered with Picked carrying the entity GUID and the modifiers")
{
    Fixture fixture;
    fixture.Click(120, 80, /*ctrl*/ true, /*shift*/ false);

    REQUIRE(fixture.picking.HasPending());
    const auto request = fixture.picking.TakePending();
    REQUIRE(request.has_value());
    CHECK(request->kind == PickRequestKind::Click);
    CHECK(request->x == 120);
    CHECK(request->y == 80);
    CHECK_FALSE(fixture.picking.HasPending());
    CHECK(fixture.picking.GetInFlightCount() == 1);
    // GPU が読み戻すまでは、何も送らない。
    CHECK(fixture.sent.empty());

    fixture.picking.Complete(request->id, ENTITY_SEVEN, SCENE_ID);

    REQUIRE(fixture.sent.size() == 1);
    CHECK(fixture.sent[0].type == Picked::TYPE_NAME);
    CHECK(fixture.sent[0].kind == SDEngine::EditorLink::MessageKind::Event);
    const auto picked = ReadMessage<Picked>(fixture.sent[0]);
    REQUIRE(picked.has_value());
    CHECK(picked->view_id == 0);
    CHECK(picked->guid == TestGuid(7).ToString());
    CHECK(picked->guid.is_string());
    CHECK(picked->ctrl);
    CHECK_FALSE(picked->shift);
    // クリックした画素の座標（D-EDT-40）。
    CHECK(picked->x == 120);
    CHECK(picked->y == 80);
    CHECK(fixture.picking.GetInFlightCount() == 0);
}

TEST_CASE("Shift is carried the same way, and the modifiers are the ones at the press")
{
    Fixture fixture;
    fixture.picking.HandleInput({.type = InputEventType::MouseDown, .button = MouseButton::Left, .shift = true});
    // 離すときには、押していない。
    fixture.picking.HandleInput({.type = InputEventType::MouseUp, .button = MouseButton::Left});
    const auto request = fixture.picking.TakePending();
    REQUIRE(request.has_value());

    fixture.picking.Complete(request->id, ENTITY_SEVEN, SCENE_ID);

    const auto picked = ReadMessage<Picked>(fixture.sent.at(0));
    REQUIRE(picked.has_value());
    CHECK_FALSE(picked->ctrl);
    CHECK(picked->shift);
}

TEST_CASE("an empty pixel and a number that no longer names an entity are answered with a null GUID")
{
    Fixture fixture;
    fixture.Click(10, 10);
    fixture.picking.Complete(fixture.picking.TakePending()->id, 0, SCENE_ID);
    fixture.Click(10, 10);
    // 番号 99 は、削除された（Scene が引けない）エンティティ。
    fixture.picking.Complete(fixture.picking.TakePending()->id, 99, SCENE_ID);

    REQUIRE(fixture.sent.size() == 2);
    for (const Envelope& envelope : fixture.sent)
    {
        const auto picked = ReadMessage<Picked>(envelope);
        REQUIRE(picked.has_value());
        CHECK(picked->guid.is_null());
        // 何にも当たらなくても、座標は送る（D-EDT-40）。
        CHECK(picked->x == 10);
        CHECK(picked->y == 10);
    }
    // 通信上の値も null（空の文字列ではない）。
    CHECK(fixture.sent[0].body.at("guid").is_null());
}

TEST_CASE("only a left press and release without Alt and without moving is a click")
{
    Fixture fixture;
    // Alt+左ドラッグはカメラの回転。
    fixture.picking.HandleInput(Mouse(InputEventType::MouseDown, MouseButton::Left, 50, 50, /*alt*/ true));
    fixture.picking.HandleInput(Mouse(InputEventType::MouseUp, MouseButton::Left, 50, 50, true));
    CHECK_FALSE(fixture.picking.HasPending());

    // 右ボタン、中ボタン。
    fixture.picking.HandleInput(Mouse(InputEventType::MouseDown, MouseButton::Right, 50, 50));
    fixture.picking.HandleInput(Mouse(InputEventType::MouseUp, MouseButton::Right, 50, 50));
    fixture.picking.HandleInput(Mouse(InputEventType::MouseDown, MouseButton::Middle, 50, 50));
    fixture.picking.HandleInput(Mouse(InputEventType::MouseUp, MouseButton::Middle, 50, 50));
    CHECK_FALSE(fixture.picking.HasPending());

    // 左ボタンを押して、大きく動かして離した（ドラッグ）。
    fixture.picking.HandleInput(Mouse(InputEventType::MouseDown, MouseButton::Left, 50, 50));
    fixture.picking.HandleInput(Mouse(InputEventType::MouseUp, MouseButton::Left, 90, 50));
    CHECK_FALSE(fixture.picking.HasPending());

    // 押さずに離した。
    fixture.picking.HandleInput(Mouse(InputEventType::MouseUp, MouseButton::Left, 50, 50));
    CHECK_FALSE(fixture.picking.HasPending());

    // 押したあとに右ボタンを押した（押下は捨てる）。
    fixture.picking.HandleInput(Mouse(InputEventType::MouseDown, MouseButton::Left, 50, 50));
    fixture.picking.HandleInput(Mouse(InputEventType::MouseDown, MouseButton::Right, 50, 50));
    fixture.picking.HandleInput(Mouse(InputEventType::MouseUp, MouseButton::Left, 50, 50));
    CHECK_FALSE(fixture.picking.HasPending());

    // フォーカスを失った（Reset）。
    fixture.picking.HandleInput(Mouse(InputEventType::MouseDown, MouseButton::Left, 50, 50));
    fixture.picking.HandleInput({.type = InputEventType::Reset});
    fixture.picking.HandleInput(Mouse(InputEventType::MouseUp, MouseButton::Left, 50, 50));
    CHECK_FALSE(fixture.picking.HasPending());

    // 数画素のぶれは、クリック。
    fixture.picking.HandleInput(Mouse(InputEventType::MouseDown, MouseButton::Left, 50, 50));
    fixture.picking.HandleInput(Mouse(InputEventType::MouseUp, MouseButton::Left, 52, 48));
    CHECK(fixture.picking.HasPending());
    CHECK(fixture.sent.empty());
}

TEST_CASE("an unprocessed click is replaced by the newest one")
{
    Fixture fixture;
    fixture.Click(10, 10);
    fixture.Click(30, 40);

    const auto request = fixture.picking.TakePending();
    REQUIRE(request.has_value());
    CHECK(request->x == 30);
    CHECK(request->y == 40);
    CHECK_FALSE(fixture.picking.TakePending().has_value());
}

TEST_CASE("PickAt is answered with the GUID, the same corr and ok, and only the newest one is processed")
{
    Fixture fixture;
    fixture.SendPickAt(5, 6, /*corr*/ 11);
    fixture.SendPickAt(70, 80, /*corr*/ 12);

    const auto request = fixture.picking.TakePending();
    REQUIRE(request.has_value());
    CHECK(request->kind == PickRequestKind::Query);
    CHECK(request->x == 70);
    CHECK(request->y == 80);
    CHECK(request->corr == 12);
    CHECK_FALSE(fixture.picking.TakePending().has_value());
    // 古いほうの 11 は捨てる（応答しない）。
    CHECK(fixture.sent.empty());

    fixture.picking.Complete(request->id, ENTITY_SEVEN, SCENE_ID);

    REQUIRE(fixture.sent.size() == 1);
    CHECK(fixture.sent[0].type == PickAtResult::TYPE_NAME);
    CHECK(fixture.sent[0].kind == SDEngine::EditorLink::MessageKind::Response);
    CHECK(fixture.sent[0].corr == 12);
    CHECK(fixture.sent[0].ok == true);
    const auto result = ReadMessage<PickAtResult>(fixture.sent[0]);
    REQUIRE(result.has_value());
    CHECK(result->hit);
    CHECK(result->guid == TestGuid(7).ToString());
}

TEST_CASE("PickAt on an empty pixel misses, and other views miss at once")
{
    Fixture fixture;
    fixture.SendPickAt(5, 6, 21);
    fixture.picking.Complete(fixture.picking.TakePending()->id, 0, SCENE_ID);
    REQUIRE(fixture.sent.size() == 1);
    CHECK(fixture.sent[0].corr == 21);
    CHECK_FALSE(ReadMessage<PickAtResult>(fixture.sent[0])->hit);
    CHECK(ReadMessage<PickAtResult>(fixture.sent[0])->guid.empty());

    // Scene View（0）以外のビューは、まだ無い。深度のモードも同じ。
    fixture.SendPickAt(5, 6, 23, PickMode::Entity, /*view_id*/ 3);
    REQUIRE(fixture.sent.size() == 2);
    CHECK(fixture.sent[1].corr == 23);
    CHECK_FALSE(fixture.picking.HasPending());
    fixture.SendPickAt(5, 6, 24, PickMode::Depth, /*view_id*/ 3);
    REQUIRE(fixture.sent.size() == 3);
    CHECK(fixture.sent[2].corr == 24);
    CHECK_FALSE(fixture.picking.HasPending());
}

TEST_CASE("a click comes before a PickAt, and Cancel drops a click but answers a PickAt with a miss")
{
    Fixture fixture;
    fixture.SendPickAt(1, 2, 31);
    fixture.Click(3, 4);

    const auto first = fixture.picking.TakePending();
    const auto second = fixture.picking.TakePending();
    REQUIRE(first.has_value());
    REQUIRE(second.has_value());
    CHECK(first->kind == PickRequestKind::Click);
    CHECK(second->kind == PickRequestKind::Query);

    fixture.picking.Cancel(first->id);
    CHECK(fixture.sent.empty());
    fixture.picking.Cancel(second->id);
    REQUIRE(fixture.sent.size() == 1);
    CHECK(fixture.sent[0].corr == 31);
    CHECK_FALSE(ReadMessage<PickAtResult>(fixture.sent[0])->hit);
    CHECK(fixture.picking.GetInFlightCount() == 0);

    // 閉じた頼みへの Complete や Cancel は、何もしない。
    fixture.picking.Complete(first->id, ENTITY_SEVEN, SCENE_ID);
    fixture.picking.Cancel(second->id);
    CHECK(fixture.sent.size() == 1);
}

TEST_CASE("messages other than PickAt are left alone")
{
    Fixture fixture;
    CHECK_FALSE(fixture.picking.HandleMessage(MakeEnvelope(SDEngine::EditorLink::FocusSelection{})));
    CHECK_FALSE(fixture.picking.HasPending());
}

TEST_CASE("the clicks in InjectInput reach Picking through the camera service")
{
    using SDEngine::EditorLink::InjectInput;
    using SDEngine::EditorLink::InputEventKind;
    using SDEngine::EditorLink::InputEventMessage;
    using SDEngine::EditorLink::InputMouseButton;
    using SDEngine::EditorLink::ViewCameraService;

    Fixture fixture;
    ViewCameraService service({.test_mode = true}, [](const Envelope&) {}, [] { return SDEngine::Bounds{}; });
    service.SetInputObserver([&fixture](const InputEvent& event) { fixture.picking.HandleInput(event); });

    REQUIRE(service.HandleMessage(MakeEnvelope(InjectInput{
        .events = {
            InputEventMessage{
                .kind = InputEventKind::MouseDown, .button = InputMouseButton::Left, .x = 100, .y = 60, .ctrl = true},
            InputEventMessage{.kind = InputEventKind::MouseUp,
                              .button = InputMouseButton::Left,
                              .x = 100,
                              .y = 60,
                              .ctrl = true}}})));

    const auto request = fixture.picking.TakePending();
    REQUIRE(request.has_value());
    CHECK(request->x == 100);
    CHECK(request->y == 60);
    CHECK(request->ctrl);
    // 左クリックは、カメラを動かさない。
    CHECK(service.GetCamera().GetYawDegrees() == doctest::Approx(0.0f));
}

// PickAt の depth。深度の 1 画素を読み戻して面のワールドの位置にして、PickAtResult で返す。
namespace
{
    using SDEngine::EditorLink::DepthPickContext;
    using SDEngine::RenderPipeline::Camera;

    // 800 x 600、縦の画角 60 度、near 0.1、far 1000 のカメラ（Scene View の既定と同じ）。
    DepthPickContext MakeContext(const Camera& camera, float pivot_distance = 10.0f)
    {
        return {.eye = camera.position,
                .rotation = camera.rotation,
                .fov_y = camera.fov_y,
                .near_plane = camera.near_plane,
                .far_plane = camera.far_plane,
                .width = 800,
                .height = 600,
                .pivot_distance = pivot_distance};
    }

    // world の点が写る画素（切り捨てた整数）と、そこに書かれる深度（描画と同じ行列）。
    struct Projected
    {
        int32_t x;
        int32_t y;
        float depth;
    };

    Projected Project(const Camera& camera, const SDEngine::Float3& world)
    {
        const SDEngine::Matrix4x4 view_projection = camera.GetViewProjectionMatrix(800.0f / 600.0f);
        const SDEngine::Float3 ndc = [&] {
            const auto& m = view_projection.m;
            const float cx = world.x * m[0][0] + world.y * m[1][0] + world.z * m[2][0] + m[3][0];
            const float cy = world.x * m[0][1] + world.y * m[1][1] + world.z * m[2][1] + m[3][1];
            const float cz = world.x * m[0][2] + world.y * m[1][2] + world.z * m[2][2] + m[3][2];
            const float cw = world.x * m[0][3] + world.y * m[1][3] + world.z * m[2][3] + m[3][3];
            return SDEngine::Float3{cx / cw, cy / cw, cz / cw};
        }();
        return {.x = static_cast<int32_t>(std::floor((ndc.x * 0.5f + 0.5f) * 800.0f)),
                .y = static_cast<int32_t>(std::floor((0.5f - ndc.y * 0.5f) * 600.0f)),
                .depth = ndc.z};
    }

    float Distance(const SDEngine::Float3& a, const SDEngine::Float3& b)
    {
        return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z));
    }
}

TEST_CASE("a depth PickAt is queued apart from an entity PickAt, and only the newest depth one is kept")
{
    Fixture fixture;
    fixture.SendPickAt(5, 6, 41, PickMode::Depth);
    fixture.SendPickAt(70, 80, 42, PickMode::Depth);
    fixture.SendPickAt(9, 9, 43, PickMode::Entity);

    CHECK(fixture.sent.empty());
    // 種類ごとに最新だけ。順番は、entity の頼みが先、depth が後。
    const auto entity = fixture.picking.TakePending();
    const auto depth = fixture.picking.TakePending();
    REQUIRE(entity.has_value());
    REQUIRE(depth.has_value());
    CHECK(entity->kind == PickRequestKind::Query);
    CHECK(entity->corr == 43);
    CHECK(depth->kind == PickRequestKind::Depth);
    CHECK(depth->x == 70);
    CHECK(depth->y == 80);
    CHECK(depth->corr == 42);
    CHECK_FALSE(fixture.picking.TakePending().has_value());
    // 古い 41 には、答えない。
    CHECK(fixture.sent.empty());
}

TEST_CASE("CompleteDepth answers PickAtResult with the position on the surface, and Cancel answers a failure")
{
    Fixture fixture;
    const Camera camera = Camera::LookAt({0, 5, -10}, {0, 0, 0}, {0, 1, 0});
    const SDEngine::Float3 surface = {1.5f, 0.0f, 2.0f};
    const Projected projected = Project(camera, surface);

    fixture.SendPickAt(projected.x, projected.y, 51, PickMode::Depth);
    const auto request = fixture.picking.TakePending();
    REQUIRE(request.has_value());
    fixture.picking.CompleteDepth(request->id, projected.depth, MakeContext(camera));

    REQUIRE(fixture.sent.size() == 1);
    CHECK(fixture.sent[0].type == PickAtResult::TYPE_NAME);
    CHECK(fixture.sent[0].corr == 51);
    CHECK(fixture.sent[0].ok == true);
    const auto result = ReadMessage<PickAtResult>(fixture.sent[0]);
    REQUIRE(result.has_value());
    CHECK(result->hit);
    CHECK(result->guid.empty());
    // 1 画素の幅（この距離で約 2 cm）の内に収まる。
    CHECK(Distance({result->position.x, result->position.y, result->position.z}, surface) < 0.05f);
    CHECK(fixture.picking.GetInFlightCount() == 0);

    // 読み戻せなかった depth の頼みは、「何も無い所」とは別に、失敗（ok = false と error）として答える。
    fixture.SendPickAt(1, 1, 52, PickMode::Depth);
    fixture.picking.Cancel(fixture.picking.TakePending()->id);
    REQUIRE(fixture.sent.size() == 2);
    CHECK(fixture.sent[1].corr == 52);
    CHECK(fixture.sent[1].ok == false);
    CHECK(fixture.sent[1].error.has_value());
}

TEST_CASE("ResolveDepthPick returns the point on the ray at the pivot distance where nothing was drawn")
{
    // 回転したカメラ（ヨー 40 度、ピッチ -25 度）。何も描かれていない画素（深度 0）は、光線の上の pivot_distance の点。
    const SDEngine::Float4 yaw = {0.0f, std::sin(0.35f), 0.0f, std::cos(0.35f)};
    Camera camera;
    camera.position = {3.0f, 4.0f, -5.0f};
    camera.rotation = yaw;
    constexpr float PIVOT_DISTANCE = 7.25f;
    const DepthPickContext context = MakeContext(camera, PIVOT_DISTANCE);

    for (const auto& [x, y] : std::vector<std::pair<int32_t, int32_t>>{{0, 0}, {400, 300}, {799, 599}, {123, 456}})
    {
        const auto result = Picking::ResolveDepthPick(x, y, 0.0f, context);
        CHECK_FALSE(result.hit);
        // 注視点までの距離との差が 1e-5 以内。
        CHECK(std::abs(Distance(result.position, camera.position) - PIVOT_DISTANCE) < 1e-5f);
    }
    // 画面の中心は、カメラの前方（回転した +Z）に出る。
    const auto center = Picking::ResolveDepthPick(399, 299, 0.0f, context);
    const float forward_x = 2.0f * std::sin(0.35f) * std::cos(0.35f);
    const float forward_z = std::cos(0.35f) * std::cos(0.35f) - std::sin(0.35f) * std::sin(0.35f);
    CHECK(center.position.x == doctest::Approx(camera.position.x + forward_x * PIVOT_DISTANCE).epsilon(0.01));
    CHECK(center.position.z == doctest::Approx(camera.position.z + forward_z * PIVOT_DISTANCE).epsilon(0.01));

    // 描かれた画素（深度 > 0）でない、あるいは画面の大きさが 0 のときも、当たらない。
    DepthPickContext empty = context;
    empty.width = 0;
    CHECK_FALSE(Picking::ResolveDepthPick(1, 1, 0.5f, empty).hit);
    CHECK_FALSE(Picking::ResolveDepthPick(1, 1, 1.5f, context).hit);
}

TEST_CASE("the Reverse-Z depth is turned back into the surface position, near and far (error recorded)")
{
    // 深度から戻した誤差を、近い面と遠い面で測る。画素の中心を通る光線と面（カメラの正面に垂直な面）の
    // 交点を正解にする（画素への量子化の誤差は含めない）。float の深度（Reverse-Z）の誤差を測る。
    Camera camera;
    camera.position = {0.0f, 0.0f, 0.0f};
    camera.near_plane = 0.1f;
    camera.far_plane = 1000.0f;
    const DepthPickContext context = MakeContext(camera);
    const SDEngine::Matrix4x4 view_projection = camera.GetViewProjectionMatrix(800.0f / 600.0f);

    const float distances[] = {0.5f, 2.0f, 10.0f, 50.0f, 200.0f};
    for (const float distance : distances)
    {
        // 画素の中心の光線と、奥行き distance の面の交点を、直接作る。
        const int32_t x = 560;
        const int32_t y = 130;
        const double half_height = std::tan(static_cast<double>(camera.fov_y) * 0.5);
        const double ndc_x = (x + 0.5) / 800.0 * 2.0 - 1.0;
        const double ndc_y = 1.0 - (y + 0.5) / 600.0 * 2.0;
        const SDEngine::Float3 expected = {static_cast<float>(ndc_x * half_height * (800.0 / 600.0) * distance),
                                           static_cast<float>(ndc_y * half_height * distance), distance};
        // 描画と同じ行列で、深度を作る。
        const auto& m = view_projection.m;
        const float clip_z = expected.x * m[0][2] + expected.y * m[1][2] + expected.z * m[2][2] + m[3][2];
        const float clip_w = expected.x * m[0][3] + expected.y * m[1][3] + expected.z * m[2][3] + m[3][3];
        const float depth = clip_z / clip_w;

        const auto result = Picking::ResolveDepthPick(x, y, depth, context);
        REQUIRE(result.hit);
        const float error = Distance(result.position, expected);
        MESSAGE("Reverse-Z の誤差: 奥行き " << distance << " m で " << error << " m");
        // 許容値の暫定値（案）1e-3 m。厳しすぎるか緩すぎるかは、最後の人の確認で決める。
        CHECK(error < 1e-3f);
    }
}

TEST_CASE("a number read back from a scene that has since been replaced is not resolved in the new scene")
{
    Fixture fixture;
    fixture.Click(10, 10);
    const auto request = fixture.picking.TakePending();
    REQUIRE(request.has_value());

    // 古いシーン（SCENE_ID + 1）で描いた番号 7 は、今のシーンの 7（別のエンティティ）に当たってはいけない。
    fixture.picking.Complete(request->id, ENTITY_SEVEN, SCENE_ID + 1);

    REQUIRE(fixture.sent.size() == 1);
    const auto picked = ReadMessage<Picked>(fixture.sent[0]);
    REQUIRE(picked.has_value());
    CHECK(picked->guid.is_null());
}

// UI は ID バッファに描かないので、クリックと PickAt は、先に UI を調べる。
namespace
{
    constexpr uint32_t UI_ELEMENT = 9;

    // x が 100 未満の画素だけに UI がある。
    struct UiPickFixture
    {
        UiPickFixture()
            : picking([this](const Envelope& envelope) { this->sent.push_back(envelope); },
                      [](uint64_t, uint32_t index) -> std::optional<SDEngine::Guid> {
                          return index == ENTITY_SEVEN ? std::optional<SDEngine::Guid>(TestGuid(7)) : std::nullopt;
                      },
                      [](int32_t x, int32_t) -> std::optional<SDEngine::Guid> {
                          return x < 100 ? std::optional<SDEngine::Guid>(TestGuid(UI_ELEMENT)) : std::nullopt;
                      })
        {
        }

        void Click(float x, float y, bool ctrl = false)
        {
            this->picking.HandleInput(
                {.type = InputEventType::MouseDown, .button = MouseButton::Left, .x = x, .y = y, .ctrl = ctrl});
            this->picking.HandleInput(
                {.type = InputEventType::MouseUp, .button = MouseButton::Left, .x = x, .y = y, .ctrl = ctrl});
        }

        std::vector<Envelope> sent;
        Picking picking;
    };
}

TEST_CASE("picking: ui hit skips the gpu request")
{
    UiPickFixture fixture;

    fixture.Click(50.0f, 60.0f, true);

    CHECK_FALSE(fixture.picking.HasPending());
    REQUIRE(fixture.sent.size() == 1);
    const auto picked = ReadMessage<Picked>(fixture.sent[0]);
    REQUIRE(picked.has_value());
    CHECK(picked->guid == TestGuid(UI_ELEMENT).ToString());
    CHECK(picked->ctrl);
    CHECK(picked->x == 50);
    CHECK(picked->y == 60);

    // PickAt の Entity も、同じ順で UI を先に返す。
    Envelope request = MakeEnvelope(PickAt{.view_id = 0, .x = 50, .y = 60, .mode = PickMode::Entity});
    request.corr = 31;
    REQUIRE(fixture.picking.HandleMessage(request));
    CHECK_FALSE(fixture.picking.HasPending());
    REQUIRE(fixture.sent.size() == 2);
    const auto result = ReadMessage<PickAtResult>(fixture.sent[1]);
    REQUIRE(result.has_value());
    CHECK(result->hit);
    CHECK(result->guid == TestGuid(UI_ELEMENT).ToString());
    CHECK(fixture.sent[1].corr == 31);

    // Depth は、UI を見ない。
    Envelope depth = MakeEnvelope(PickAt{.view_id = 0, .x = 50, .y = 60, .mode = PickMode::Depth});
    depth.corr = 32;
    REQUIRE(fixture.picking.HandleMessage(depth));
    CHECK(fixture.picking.HasPending());
}

TEST_CASE("picking: ui miss falls back to the id buffer")
{
    UiPickFixture fixture;

    fixture.Click(300.0f, 60.0f);

    CHECK(fixture.picking.HasPending());
    CHECK(fixture.sent.empty());
    const auto request = fixture.picking.TakePending();
    REQUIRE(request.has_value());
    CHECK(request->kind == PickRequestKind::Click);
    fixture.picking.Complete(request->id, ENTITY_SEVEN, SCENE_ID);
    REQUIRE(fixture.sent.size() == 1);
    CHECK(ReadMessage<Picked>(fixture.sent[0])->guid == TestGuid(7).ToString());

    Envelope query = MakeEnvelope(PickAt{.view_id = 0, .x = 300, .y = 60, .mode = PickMode::Entity});
    query.corr = 33;
    REQUIRE(fixture.picking.HandleMessage(query));
    CHECK(fixture.picking.HasPending());
}

TEST_CASE("picking: late id result does not override a ui click")
{
    UiPickFixture fixture;

    // 前のクリックは、ID バッファの結果待ち（1 つは取り出し済み、1 つは未処理）。
    fixture.Click(300.0f, 60.0f);
    const auto in_flight = fixture.picking.TakePending();
    REQUIRE(in_flight.has_value());
    fixture.Click(310.0f, 60.0f);
    fixture.Click(50.0f, 60.0f);

    CHECK_FALSE(fixture.picking.HasPending());
    fixture.picking.Complete(in_flight->id, ENTITY_SEVEN, SCENE_ID);

    REQUIRE(fixture.sent.size() == 1);
    CHECK(ReadMessage<Picked>(fixture.sent[0])->guid == TestGuid(UI_ELEMENT).ToString());
    CHECK(fixture.picking.GetInFlightCount() == 0);
}
