#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "Common/TestGuid.h"
#include "EditorLink/Picking.h"
#include "EditorLink/ViewCameraService.h"

// FR-SV-04: クリック選択。左クリックと PickAt を ID バッファの読み戻しの頼みにし、番号を GUID に直して Picked と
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

TEST_CASE("PickAt on an empty pixel misses, and the depth mode and other views miss at once")
{
    Fixture fixture;
    fixture.SendPickAt(5, 6, 21);
    fixture.picking.Complete(fixture.picking.TakePending()->id, 0, SCENE_ID);
    REQUIRE(fixture.sent.size() == 1);
    CHECK(fixture.sent[0].corr == 21);
    CHECK_FALSE(ReadMessage<PickAtResult>(fixture.sent[0])->hit);
    CHECK(ReadMessage<PickAtResult>(fixture.sent[0])->guid.empty());

    // 深度（面の位置）は FR-PLC-02。ここでは、頼みにせず、当たらなかったとしてすぐ返す。
    fixture.SendPickAt(5, 6, 22, PickMode::Depth);
    REQUIRE(fixture.sent.size() == 2);
    CHECK(fixture.sent[1].corr == 22);
    CHECK_FALSE(ReadMessage<PickAtResult>(fixture.sent[1])->hit);
    CHECK_FALSE(fixture.picking.HasPending());

    // Scene View（0）以外のビューは、まだ無い。
    fixture.SendPickAt(5, 6, 23, PickMode::Entity, /*view_id*/ 3);
    REQUIRE(fixture.sent.size() == 3);
    CHECK(fixture.sent[2].corr == 23);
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
