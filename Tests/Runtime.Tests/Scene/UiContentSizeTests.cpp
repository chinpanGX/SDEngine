#include <cmath>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "Common/AllocationCounter.h"
#include "Common/TestGuid.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/EntityInfo.h"
#include "Scene/Hierarchy.h"
#include "Scene/Scene.h"
#include "Scene/SceneDigest.h"
#include "Scene/SceneLoader.h"
#include "Scene/SceneWriter.h"
#include "Scene/Transform.h"
#include "Scene/UI/Canvas.h"
#include "Scene/UI/ContentSizeFitter.h"
#include "Scene/UI/Image.h"
#include "Scene/UI/LayoutElement.h"
#include "Scene/UI/LayoutGroup.h"
#include "Scene/UI/RectTransform.h"
#include "Scene/UI/Text.h"
#include "Scene/UI/UiContentProvider.h"
#include "Scene/UI/UiLayoutResult.h"
#include "Scene/UI/UiLayoutSystem.h"

// 中身に合わせて大きさを決める Content Size Fitter。期待値は手で計算した値。
namespace
{
    using SDEngine::AssetRef;
    using SDEngine::Vector2;
    using SDEngine::Scene::Canvas;
    using SDEngine::Scene::ContentFitMode;
    using SDEngine::Scene::ContentSizeFitter;
    using SDEngine::Scene::Entity;
    using SDEngine::Scene::EntityInfo;
    using SDEngine::Scene::GridLayoutGroup;
    using SDEngine::Scene::Image;
    using SDEngine::Scene::LayoutElement;
    using SDEngine::Scene::RectTransform;
    using SDEngine::Scene::Text;
    using SDEngine::Scene::Transform;
    using SDEngine::Scene::UiLayoutResult;
    using SDEngine::Scene::VerticalLayoutGroup;
    using SDEngine::Tests::TestGuid;

    constexpr ContentSizeFitter FIT_BOTH{.horizontal_fit = ContentFitMode::PreferredSize,
                                         .vertical_fit = ContentFitMode::PreferredSize};
    constexpr ContentSizeFitter FIT_HEIGHT{.vertical_fit = ContentFitMode::PreferredSize};

    // 1 字の幅は 10、1 行の高さは 20。
    struct FakeContent final : SDEngine::Scene::IUiContentProvider
    {
        float GetTextWidth(const SDEngine::Guid&, const Text& text) override
        {
            return static_cast<float>(text.text.size()) * 10.0f;
        }

        float GetTextHeight(const SDEngine::Guid& guid, const Text& text, float width) override
        {
            return width > 0.0f ? std::ceil(this->GetTextWidth(guid, text) / width) * 20.0f : 0.0f;
        }

        std::optional<Vector2> GetImageSize(const AssetRef&) override
        {
            return Vector2{64.0f, 32.0f};
        }
    };

    struct FitterFixture
    {
        SDEngine::Scene::Scene scene;
        SDEngine::Scene::UiLayoutSystem system;
        FakeContent content;
        uint32_t next_id = 1;
        Entity canvas = this->Make();

        FitterFixture()
        {
            this->scene.SetUiScreenSize(SDEngine::Scene::UiScreenSize{800, 600});
            SDEngine::Scene::SetUiContentProvider(&this->content);
            this->canvas.Add(Canvas{});
        }

        ~FitterFixture()
        {
            SDEngine::Scene::SetUiContentProvider(nullptr);
        }

        FitterFixture(const FitterFixture&) = delete;
        FitterFixture& operator=(const FitterFixture&) = delete;

        // parent の最後の子として作る。
        Entity Make(std::optional<Entity> parent = std::nullopt)
        {
            Entity entity = *this->scene.CreateEntity(TestGuid(this->next_id++));
            entity.Add(EntityInfo{});
            entity.Add(Transform{});
            if (parent)
            {
                const uint32_t index =
                    parent->Has<SDEngine::Scene::Children>()
                        ? static_cast<uint32_t>(parent->Read<SDEngine::Scene::Children>().children.size())
                        : 0;
                REQUIRE(this->scene.SetParent(entity, *parent, index).has_value());
            }
            return entity;
        }

        Entity MakeRect(Entity parent, Vector2 size, Vector2 pivot = {0.5f, 0.5f})
        {
            Entity entity = this->Make(parent);
            entity.Add(RectTransform{.size_delta = size, .pivot = pivot});
            return entity;
        }

        Entity MakeText(Entity parent, Vector2 size, size_t length, const ContentSizeFitter& fitter)
        {
            Entity entity = this->MakeRect(parent, size);
            entity.Add(Text{.text = std::string(length, 'a')});
            entity.Add(fitter);
            return entity;
        }

        void Update()
        {
            this->system.Update(this->scene);
        }
    };

    VerticalLayoutGroup MakeVertical(float spacing, bool control = false, bool expand = false)
    {
        VerticalLayoutGroup group;
        group.spacing = spacing;
        group.child_control_width = control;
        group.child_control_height = control;
        group.child_force_expand_width = expand;
        group.child_force_expand_height = expand;
        return group;
    }

    // Padding の上と下が 10、Spacing 5。
    VerticalLayoutGroup MakeList()
    {
        VerticalLayoutGroup group = MakeVertical(5.0f);
        group.padding_top = 10;
        group.padding_bottom = 10;
        return group;
    }

    // 親の左上から見た四角。回転と拡大の無い要素だけで使う。
    struct Box
    {
        float left = 0.0f;
        float top = 0.0f;
        float width = 0.0f;
        float height = 0.0f;
    };

    const UiLayoutResult& GetResult(Entity entity)
    {
        REQUIRE(entity.Has<UiLayoutResult>());
        return entity.Read<UiLayoutResult>();
    }

    void CheckNear(float actual, float expected)
    {
        CAPTURE(actual);
        CAPTURE(expected);
        CHECK(std::abs(actual - expected) <= 0.01f);
    }

    void CheckSize(Entity entity, Vector2 expected)
    {
        const Vector2 size = GetResult(entity).rect.size;
        CheckNear(size.x, expected.x);
        CheckNear(size.y, expected.y);
    }

    void CheckBox(Entity entity, Entity parent, const Box& expected)
    {
        const UiLayoutResult& own = GetResult(entity);
        const UiLayoutResult& outer = GetResult(parent);
        CheckNear(own.world._41 + own.rect.min.x - outer.world._41 - outer.rect.min.x, expected.left);
        CheckNear(outer.world._42 + outer.rect.min.y + outer.rect.size.y - own.world._42 - own.rect.min.y -
                      own.rect.size.y,
                  expected.top);
        CheckSize(entity, {expected.width, expected.height});
    }

    struct Placed
    {
        SDEngine::Scene::UiRect rect;
        DirectX::XMFLOAT4X4 world;
    };

    Placed GetPlaced(Entity entity)
    {
        const UiLayoutResult& result = GetResult(entity);
        return {result.rect, result.world};
    }

    bool HasSameBits(const Placed& a, const Placed& b)
    {
        return std::memcmp(&a.rect, &b.rect, sizeof(a.rect)) == 0 &&
               std::memcmp(&a.world, &b.world, sizeof(a.world)) == 0;
    }

    struct FittedList
    {
        Entity parent;
        Entity first;
        Entity second;
    };

    // 大きさを決めない縦の Layout Group の中に、高さだけを合わせる子と、普通の子を並べる。
    FittedList MakeFittedList(FitterFixture& fixture)
    {
        const Entity parent = fixture.MakeRect(fixture.canvas, {200.0f, 300.0f});
        parent.Add(MakeVertical(5.0f));
        const Entity first = fixture.MakeRect(parent, {100.0f, 100.0f});
        first.Add(LayoutElement{.preferred_height = 60.0f});
        first.Add(FIT_HEIGHT);
        return {parent, first, fixture.MakeRect(parent, {50.0f, 20.0f})};
    }

    void CheckFittedChildren(const FittedList& list)
    {
        CheckBox(list.first, list.parent, {0.0f, 0.0f, 100.0f, 60.0f});
        CheckBox(list.second, list.parent, {0.0f, 65.0f, 50.0f, 20.0f});
    }
}

TEST_CASE("ui content size: text change resizes in the same update")
{
    FitterFixture fixture;
    const Entity text = fixture.MakeText(fixture.canvas, {100.0f, 100.0f}, 5, FIT_BOTH);
    fixture.Update();
    CheckSize(text, {50.0f, 20.0f});

    text.Get<Text>().text = std::string(12, 'a');
    fixture.Update();
    CheckSize(text, {120.0f, 20.0f});
}

TEST_CASE("ui content size: image uses its own size")
{
    FitterFixture fixture;
    const Entity image = fixture.MakeRect(fixture.canvas, {100.0f, 100.0f});
    image.Add(Image{});
    image.Add(FIT_BOTH);
    fixture.Update();
    CheckSize(image, {64.0f, 32.0f});
}

TEST_CASE("ui content size: height follows the child count")
{
    FitterFixture fixture;
    const Entity list = fixture.MakeRect(fixture.canvas, {200.0f, 300.0f});
    list.Add(MakeList());
    list.Add(FIT_HEIGHT);
    std::vector<Entity> children;
    const auto check_count = [&](size_t count, float height) {
        CAPTURE(count);
        while (children.size() < count)
        {
            children.push_back(fixture.MakeRect(list, {50.0f, 20.0f}));
        }
        while (children.size() > count)
        {
            fixture.scene.DestroyEntity(children.back());
            children.pop_back();
        }
        fixture.Update();
        CheckSize(list, {200.0f, height});
    };
    check_count(2, 65.0f);
    check_count(5, 140.0f);
    check_count(0, 20.0f);
}

TEST_CASE("ui content size: wraps at the current width")
{
    FitterFixture fixture;
    const Entity text = fixture.MakeText(fixture.canvas, {100.0f, 100.0f}, 30, FIT_HEIGHT);
    fixture.Update();
    CheckSize(text, {100.0f, 60.0f});

    text.Get<RectTransform>().size_delta.x = 150.0f;
    fixture.Update();
    CheckSize(text, {150.0f, 40.0f});
}

TEST_CASE("ui content size: pivot does not move")
{
    for (const Vector2 pivot : {Vector2{0.0f, 1.0f}, Vector2{0.5f, 0.5f}, Vector2{1.0f, 0.0f}})
    {
        CAPTURE(pivot.x);
        FitterFixture fixture;
        const Entity list = fixture.MakeRect(fixture.canvas, {200.0f, 300.0f}, pivot);
        list.Add(MakeList());
        list.Add(FIT_HEIGHT);
        for (int i = 0; i < 2; ++i)
        {
            fixture.MakeRect(list, {50.0f, 20.0f});
        }
        fixture.Update();
        CheckSize(list, {200.0f, 65.0f});
        const DirectX::XMFLOAT4X4 before = GetResult(list).world;

        for (int i = 0; i < 3; ++i)
        {
            fixture.MakeRect(list, {50.0f, 20.0f});
        }
        fixture.Update();
        CheckSize(list, {200.0f, 140.0f});
        CheckNear(GetResult(list).rect.min.y, -140.0f * pivot.y);
        const DirectX::XMFLOAT4X4 after = GetResult(list).world;
        CHECK(after._41 == before._41);
        CHECK(after._42 == before._42);
        CHECK(after._43 == before._43);
    }
}

TEST_CASE("ui content size: stretched anchors keep the pivot")
{
    FitterFixture fixture;
    const Entity parent = fixture.MakeRect(fixture.canvas, {400.0f, 300.0f});
    const Entity text = fixture.MakeText(parent, {0.0f, 0.0f}, 12, FIT_BOTH);
    text.Get<RectTransform>().anchor_min = {0.0f, 0.0f};
    text.Get<RectTransform>().anchor_max = {1.0f, 1.0f};
    fixture.Update();
    CheckBox(text, parent, {140.0f, 140.0f, 120.0f, 20.0f});
    CheckNear(GetResult(text).world._41, GetResult(parent).world._41);
    CheckNear(GetResult(text).world._42, GetResult(parent).world._42);
}

TEST_CASE("ui content size: min size")
{
    FitterFixture fixture;
    constexpr ContentSizeFitter FIT_MIN{.horizontal_fit = ContentFitMode::MinSize,
                                        .vertical_fit = ContentFitMode::MinSize};
    const Entity element = fixture.MakeRect(fixture.canvas, {100.0f, 100.0f});
    element.Add(
        LayoutElement{.min_width = 30.0f, .min_height = 15.0f, .preferred_width = 80.0f, .preferred_height = 40.0f});
    element.Add(FIT_MIN);
    const Entity text = fixture.MakeText(fixture.canvas, {100.0f, 100.0f}, 5, FIT_MIN);
    fixture.Update();
    CheckSize(element, {30.0f, 15.0f});
    CheckSize(text, {0.0f, 0.0f});
}

TEST_CASE("ui content size: group uses the fitted child")
{
    FitterFixture fixture;
    const FittedList list = MakeFittedList(fixture);
    fixture.Update();
    CheckSize(list.parent, {200.0f, 300.0f});
    CheckFittedChildren(list);
}

TEST_CASE("ui content size: group total uses the fitted child")
{
    FitterFixture fixture;
    const FittedList list = MakeFittedList(fixture);
    list.parent.Add(FIT_HEIGHT);
    fixture.Update();
    CheckSize(list.parent, {200.0f, 85.0f});
    CheckFittedChildren(list);
}

TEST_CASE("ui content size: controlled child is fitted after the group")
{
    FitterFixture fixture;
    const Entity parent = fixture.MakeRect(fixture.canvas, {200.0f, 300.0f});
    parent.Add(MakeVertical(10.0f, true, true));
    const Entity first = fixture.MakeRect(parent, {100.0f, 100.0f}, {0.25f, 0.75f});
    first.Add(LayoutElement{.preferred_width = 80.0f, .preferred_height = 40.0f});
    first.Add(FIT_BOTH);
    const Entity second = fixture.MakeRect(parent, {100.0f, 100.0f});
    second.Add(LayoutElement{.preferred_width = 60.0f, .preferred_height = 30.0f});
    fixture.Update();
    CheckBox(first, parent, {30.0f, 27.5f, 80.0f, 40.0f});
    CheckBox(second, parent, {0.0f, 160.0f, 200.0f, 140.0f});

    const UiLayoutResult& result = GetResult(first);
    CheckNear(result.rect.min.x, -20.0f);
    CheckNear(result.rect.min.y, -30.0f);
    CheckNear(result.world._41 - GetResult(parent).world._41, -50.0f);
    CheckNear(result.world._42 - GetResult(parent).world._42, 112.5f);
}

TEST_CASE("ui content size: grid child is fitted after the group")
{
    // 幅を合わせる指定があっても、最後の幅は Cell Size になる。
    for (const ContentSizeFitter& fitter : {FIT_HEIGHT, FIT_BOTH})
    {
        CAPTURE(static_cast<uint32_t>(fitter.horizontal_fit));
        FitterFixture fixture;
        const Entity parent = fixture.MakeRect(fixture.canvas, {210.0f, 300.0f});
        GridLayoutGroup grid;
        grid.cell_size = {100.0f, 100.0f};
        grid.spacing = {10.0f, 10.0f};
        parent.Add(grid);
        const Entity first = fixture.MakeRect(parent, {70.0f, 20.0f});
        const Entity second = fixture.MakeRect(parent, {70.0f, 20.0f}, {0.25f, 0.75f});
        second.Add(LayoutElement{.preferred_width = 80.0f, .preferred_height = 40.0f});
        second.Add(fitter);
        const Entity third = fixture.MakeRect(parent, {70.0f, 20.0f});
        fixture.Update();
        CheckBox(first, parent, {0.0f, 0.0f, 100.0f, 100.0f});
        CheckBox(second, parent, {110.0f, 15.0f, 100.0f, 40.0f});
        CheckBox(third, parent, {0.0f, 110.0f, 100.0f, 100.0f});
    }
}

TEST_CASE("ui content size: grid child lays out its content at the cell width")
{
    FitterFixture fixture;
    const Entity parent = fixture.MakeRect(fixture.canvas, {210.0f, 300.0f});
    GridLayoutGroup grid;
    grid.cell_size = {100.0f, 100.0f};
    parent.Add(grid);
    const Entity child = fixture.MakeRect(parent, {70.0f, 20.0f}, {0.25f, 0.75f});
    child.Add(LayoutElement{.preferred_width = 80.0f, .preferred_height = 40.0f});
    child.Add(FIT_BOTH);
    const Entity inner = fixture.MakeRect(child, {0.0f, 0.0f});
    inner.Get<RectTransform>().anchor_min = {0.0f, 0.0f};
    inner.Get<RectTransform>().anchor_max = {1.0f, 1.0f};
    fixture.Update();
    // Pivot は動かないので、高さ 40 の上の端は、セルの上から 25 - 10 の所になる。
    CheckBox(child, parent, {0.0f, 15.0f, 100.0f, 40.0f});
    CheckBox(inner, child, {0.0f, 0.0f, 100.0f, 40.0f});
}

TEST_CASE("ui content size: grid child text wraps at the cell width")
{
    for (const ContentFitMode horizontal : {ContentFitMode::MinSize, ContentFitMode::PreferredSize})
    {
        CAPTURE(static_cast<uint32_t>(horizontal));
        FitterFixture fixture;
        const Entity parent = fixture.MakeRect(fixture.canvas, {210.0f, 300.0f});
        GridLayoutGroup grid;
        grid.cell_size = {100.0f, 100.0f};
        parent.Add(grid);
        const Entity text = fixture.MakeText(
            parent, {70.0f, 20.0f}, 30,
            ContentSizeFitter{.horizontal_fit = horizontal, .vertical_fit = ContentFitMode::PreferredSize});
        fixture.Update();
        CheckSize(text, {100.0f, 60.0f});
    }
}

TEST_CASE("ui content size: fitter without a rect transform is ignored")
{
    FitterFixture fixture;
    const Entity plain = fixture.Make(fixture.canvas);
    plain.Add(LayoutElement{.preferred_width = 80.0f, .preferred_height = 40.0f});
    plain.Add(FIT_BOTH);
    const Entity child = fixture.MakeRect(plain, {20.0f, 10.0f});
    child.Get<RectTransform>().anchor_min = {0.0f, 0.0f};
    child.Get<RectTransform>().anchor_max = {1.0f, 1.0f};
    fixture.Update();
    const Placed with_fitter = GetPlaced(child);
    CHECK(with_fitter.rect.size == Vector2{20.0f, 10.0f});

    plain.Remove<ContentSizeFitter>();
    fixture.Update();
    CHECK(HasSameBits(GetPlaced(child), with_fitter));
}

TEST_CASE("ui content size: saved values are unchanged")
{
    FitterFixture fixture;
    const Entity text = fixture.MakeText(fixture.canvas, {100.0f, 100.0f}, 5, FIT_BOTH);
    const RectTransform before = text.Read<RectTransform>();
    const auto digest_before = SDEngine::Scene::ComputeSceneDigest(fixture.scene);
    fixture.Update();
    CheckSize(text, {50.0f, 20.0f});

    const RectTransform& after = text.Read<RectTransform>();
    CHECK(after.anchor_min == before.anchor_min);
    CHECK(after.anchor_max == before.anchor_max);
    CHECK(after.anchored_position == before.anchored_position);
    CHECK(after.size_delta == before.size_delta);
    CHECK(after.pivot == before.pivot);
    CHECK(SDEngine::Scene::ComputeSceneDigest(fixture.scene) == digest_before);
}

TEST_CASE("ui content size: disabled and root canvas")
{
    FitterFixture fixture;
    const Entity text = fixture.MakeRect(fixture.canvas, {100.0f, 100.0f});
    text.Add(Text{.text = "aaaaa"});
    fixture.canvas.Add(LayoutElement{.preferred_width = 80.0f, .preferred_height = 40.0f});
    fixture.Update();
    const Placed text_before = GetPlaced(text);
    const Placed canvas_before = GetPlaced(fixture.canvas);

    ContentSizeFitter disabled = FIT_BOTH;
    disabled.enabled = false;
    text.Add(disabled);
    fixture.canvas.Add(FIT_BOTH);
    // 別の要素の Content Size Fitter で、集計の段を必ず動かす。
    const Entity other = fixture.MakeText(fixture.canvas, {100.0f, 100.0f}, 5, FIT_BOTH);
    fixture.Update();
    CheckSize(other, {50.0f, 20.0f});
    CHECK(HasSameBits(GetPlaced(text), text_before));
    CHECK(HasSameBits(GetPlaced(fixture.canvas), canvas_before));
}

TEST_CASE("ui content size: steady frame does not allocate")
{
    FitterFixture fixture;
    const Entity text = fixture.MakeText(fixture.canvas, {100.0f, 100.0f}, 5, FIT_BOTH);
    text.Add(MakeList());
    for (int i = 0; i < 5; ++i)
    {
        fixture.MakeRect(text, {60.0f, 20.0f});
    }
    for (int frame = 0; frame < 3; ++frame)
    {
        fixture.Update();
    }
    CheckSize(text, {60.0f, 140.0f});
    const uint64_t layout_id = GetResult(text).layout_id;
    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    fixture.Update();
    CHECK(SDEngine::Tests::GetThreadAllocationCount() - before == 0);
    CHECK(GetResult(text).layout_id == layout_id);
}

TEST_CASE("ui components: content size fitter round trip")
{
    REQUIRE(SDEngine::Scene::ComponentRegistry::Get().Find("ContentSizeFitter").has_value());
    CHECK(ContentSizeFitter{}.enabled);
    CHECK(ContentSizeFitter{}.horizontal_fit == ContentFitMode::Unconstrained);
    CHECK(ContentSizeFitter{}.vertical_fit == ContentFitMode::Unconstrained);

    SDEngine::Scene::Scene scene;
    const SDEngine::Guid guid = TestGuid(1);
    Entity entity = *scene.CreateEntity(guid);
    entity.Add(EntityInfo{.name = "ui"});
    entity.Add(Transform{});
    entity.Add(RectTransform{});
    entity.Add(ContentSizeFitter{
        .enabled = false, .horizontal_fit = ContentFitMode::MinSize, .vertical_fit = ContentFitMode::PreferredSize});

    const auto text = SDEngine::Scene::WriteSceneYaml(scene);
    REQUIRE(text.has_value());
    CAPTURE(*text);
    for (const char* name : {"ContentSizeFitter", "m_Enabled:", "m_HorizontalFit:", "m_VerticalFit:"})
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
    REQUIRE(loaded_entity->Has<ContentSizeFitter>());
    const ContentSizeFitter& fitter = loaded_entity->Read<ContentSizeFitter>();
    CHECK(!fitter.enabled);
    CHECK(fitter.horizontal_fit == ContentFitMode::MinSize);
    CHECK(fitter.vertical_fit == ContentFitMode::PreferredSize);
}
