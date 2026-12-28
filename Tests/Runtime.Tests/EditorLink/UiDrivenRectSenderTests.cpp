#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <span>
#include <vector>

#include <doctest/doctest.h>

#include "Common/AllocationCounter.h"
#include "EditorLink/Protocol/Messages.h"
#include "EditorLink/UiDrivenRectSender.h"
#include "EditorLink/UiSceneFixture.h"
#include "Scene/UI/UiDrivenAnchors.h"

// 選んだ UI の、並べる部品が決めた値の送信。期待値は、Unity の式を手で計算した値。
namespace
{
    using SDEngine::Guid;
    using SDEngine::Vector2;
    using SDEngine::EditorLink::Envelope;
    using SDEngine::EditorLink::ReadMessage;
    using SDEngine::EditorLink::UiDrivenRect;
    using SDEngine::EditorLink::UiDrivenRectSender;
    using SDEngine::Scene::Entity;
    using SDEngine::Scene::RectTransform;
    using SDEngine::Scene::VerticalLayoutGroup;
    using SDEngine::Tests::UiSceneFixture;

    constexpr double TOLERANCE = 0.01;

    // 縦の Layout Group の親（400×200、Padding は左 10、右 20、上 30、下 40）と、50×20 の子 A。
    struct SenderFixture
    {
        UiSceneFixture ui;
        std::vector<Envelope> sent;
        UiDrivenRectSender sender{[this](const Envelope& envelope) { this->sent.push_back(envelope); }};
        UiDrivenRectSender::Clock::time_point start{};
        Entity canvas = ui.MakeCanvas();
        Entity parent = ui.MakeRect(canvas, RectTransform{.size_delta = {400.0f, 200.0f}});
        Entity child = ui.MakeRect(parent, RectTransform{.size_delta = {50.0f, 20.0f}});

        explicit SenderFixture(bool control_width)
        {
            VerticalLayoutGroup group;
            group.padding_left = 10;
            group.padding_right = 20;
            group.padding_top = 30;
            group.padding_bottom = 40;
            group.child_alignment = SDEngine::Scene::LayoutChildAlignment::UpperLeft;
            group.child_control_width = control_width;
            group.child_control_height = false;
            group.child_force_expand_width = control_width;
            group.child_force_expand_height = false;
            this->parent.Add(group);
        }

        SenderFixture(const SenderFixture&) = delete;
        SenderFixture& operator=(const SenderFixture&) = delete;

        bool Update(int64_t milliseconds, std::span<const Guid> selection)
        {
            this->ui.Update();
            return this->sender.Update(this->start + std::chrono::milliseconds(milliseconds), this->ui.scene,
                                       selection);
        }

        bool Update(int64_t milliseconds, Entity selected)
        {
            const std::array<Guid, 1> selection{selected.GetGuid()};
            return this->Update(milliseconds, selection);
        }

        [[nodiscard]] UiDrivenRect Read(size_t index) const
        {
            REQUIRE(index < this->sent.size());
            CHECK(this->sent[index].type == "UiDrivenRect");
            return *ReadMessage<UiDrivenRect>(this->sent[index]);
        }
    };

    void CheckVector(const Vector2& actual, const Vector2& expected)
    {
        CHECK(std::abs(actual.x - expected.x) <= TOLERANCE);
        CHECK(std::abs(actual.y - expected.y) <= TOLERANCE);
    }
}

TEST_CASE("ui driven rect: sends the selected driven child")
{
    SenderFixture fixture(false);
    fixture.child.Get<RectTransform>().anchored_position = {7.0f, 9.0f};

    CHECK(fixture.Update(0, fixture.child));

    REQUIRE(fixture.sent.size() == 1);
    const UiDrivenRect message = fixture.Read(0);
    CHECK(message.entity == fixture.child.GetGuid().ToString());
    CheckVector(message.anchored_position, {35.0f, -40.0f});
    CheckVector(message.size_delta, {50.0f, 20.0f});
    CheckVector(message.parent_size, {400.0f, 200.0f});
}

TEST_CASE("ui driven rect: sends the parent size under a driven parent")
{
    SenderFixture fixture(true);
    const Entity stretched = fixture.ui.MakeRect(
        fixture.child,
        RectTransform{.anchor_min = {0.0f, 0.0f}, .anchor_max = {1.0f, 1.0f}, .size_delta = {-40.0f, 0.0f}});

    CHECK(fixture.Update(0, stretched));

    REQUIRE(fixture.sent.size() == 1);
    const UiDrivenRect message = fixture.Read(0);
    CHECK(message.entity == stretched.GetGuid().ToString());
    CheckVector(message.anchored_position, {0.0f, 0.0f});
    CheckVector(message.size_delta, {-40.0f, 0.0f});
    CheckVector(message.parent_size, {370.0f, 20.0f});
}

TEST_CASE("ui driven rect: skips what the inspector does not show")
{
    SenderFixture fixture(false);
    const Entity plain = fixture.ui.Make();
    const Entity removed = fixture.ui.MakeRect(fixture.parent, RectTransform{.size_delta = {50.0f, 20.0f}});
    const Guid removed_guid = removed.GetGuid();

    CHECK_FALSE(fixture.Update(0, std::span<const Guid>{}));
    const std::array<Guid, 2> two{fixture.child.GetGuid(), removed_guid};
    CHECK_FALSE(fixture.Update(200, two));
    // 親は Canvas の子で、自分の値も祖先の大きさも、部品が決めない。
    CHECK_FALSE(fixture.Update(400, fixture.parent));
    CHECK_FALSE(fixture.Update(600, plain));
    fixture.ui.scene.DestroyEntity(removed);
    const std::array<Guid, 1> missing{removed_guid};
    CHECK_FALSE(fixture.Update(800, missing));
    // アンカーだけを部品が決める要素は、Inspector に出す値が保存した値と同じ。
    const SDEngine::Scene::UiDrivenAnchors anchors{.anchor_min = {0.0f, 0.0f}, .anchor_max = {0.5f, 1.0f}};
    Entity anchored = fixture.ui.MakeRect(fixture.canvas);
    anchored.Add(anchors);
    CHECK_FALSE(fixture.Update(1000, anchored));
    CHECK(anchored.Read<SDEngine::Scene::UiLayoutResult>().driven == SDEngine::Scene::UiDrivenFlags::Anchors);

    CHECK(fixture.sent.empty());

    // 並べる部品の子は、アンカーも決められていても、並べる部品が決めた値を送る。
    fixture.child.Add(anchors);
    CHECK(fixture.Update(1200, fixture.child));
    REQUIRE(fixture.sent.size() == 1);
    CheckVector(fixture.Read(0).anchored_position, {35.0f, -40.0f});
    CheckVector(fixture.Read(0).size_delta, {50.0f, 20.0f});
    CheckVector(fixture.Read(0).parent_size, {400.0f, 200.0f});
}

TEST_CASE("ui driven rect: sends changes at most every 100 ms")
{
    SenderFixture fixture(true);
    for (int32_t step = 0; step < 10; ++step)
    {
        fixture.parent.Get<VerticalLayoutGroup>().padding_left = 10 + step;
        fixture.Update(30 * step, fixture.child);
    }
    // 0 ms、120 ms、240 ms に送る。
    CHECK(fixture.sent.size() == 3);

    for (int32_t step = 10; step < 44; ++step)
    {
        fixture.Update(30 * step, fixture.child);
    }
    // 270 ms に変わった最後の値を、あけたあとに 1 通だけ送る。幅は 400 − 19 − 20 = 361、X は 19 + 361 × 0.5。
    REQUIRE(fixture.sent.size() == 4);
    CheckVector(fixture.Read(3).anchored_position, {199.5f, -40.0f});
    CheckVector(fixture.Read(3).size_delta, {361.0f, 20.0f});
}

TEST_CASE("ui driven rect: a new selection is sent at once")
{
    SenderFixture fixture(false);
    const Entity second = fixture.ui.MakeRect(fixture.parent, RectTransform{.size_delta = {50.0f, 20.0f}});

    CHECK(fixture.Update(0, fixture.child));
    CHECK(fixture.Update(10, second));
    CHECK(fixture.Update(20, fixture.child));

    REQUIRE(fixture.sent.size() == 3);
    CHECK(fixture.Read(0).entity == fixture.child.GetGuid().ToString());
    CHECK(fixture.Read(1).entity == second.GetGuid().ToString());
    CHECK(fixture.Read(2).entity == fixture.child.GetGuid().ToString());
}

TEST_CASE("ui driven rect: steady frame does not allocate")
{
    SenderFixture fixture(false);
    const std::array<Guid, 1> selection{fixture.child.GetGuid()};
    REQUIRE(fixture.Update(0, selection));

    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    const bool is_sent = fixture.sender.Update(fixture.start + std::chrono::seconds(1), fixture.ui.scene, selection);
    const uint64_t after = SDEngine::Tests::GetThreadAllocationCount();

    CHECK_FALSE(is_sent);
    CHECK(after - before == 0);
}
