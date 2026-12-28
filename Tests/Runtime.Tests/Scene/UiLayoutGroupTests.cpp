#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "Common/AllocationCounter.h"
#include "Common/TestGuid.h"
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
#include "Scene/UI/ContentSizeFitter.h"
#include "Scene/UI/Image.h"
#include "Scene/UI/LayoutElement.h"
#include "Scene/UI/LayoutGroup.h"
#include "Scene/UI/RectTransform.h"
#include "Scene/UI/Text.h"
#include "Scene/UI/UiContentProvider.h"
#include "Scene/UI/UiLayoutResult.h"
#include "Scene/UI/UiLayoutSystem.h"

// 縦と横の Layout Group と Layout Element。期待値は、並べ方の規則から手で計算した値。
// 規則は、Unity 6000.6.10f1（uGUI 2.6.0）で測った合計と配置に合う。
namespace
{
    using SDEngine::AssetRef;
    using SDEngine::Vector2;
    using SDEngine::Scene::Canvas;
    using SDEngine::Scene::Entity;
    using SDEngine::Scene::EntityInfo;
    using SDEngine::Scene::HorizontalLayoutGroup;
    using SDEngine::Scene::Image;
    using SDEngine::Scene::ImageType;
    using SDEngine::Scene::LayoutChildAlignment;
    using SDEngine::Scene::LayoutElement;
    using SDEngine::Scene::LinearLayoutGroupSettings;
    using SDEngine::Scene::RectTransform;
    using SDEngine::Scene::Text;
    using SDEngine::Scene::Transform;
    using SDEngine::Scene::UiLayoutResult;
    using SDEngine::Scene::UiLayoutSystem;
    using SDEngine::Scene::UiScreenSize;
    using SDEngine::Scene::VerticalLayoutGroup;
    using SDEngine::Tests::TestGuid;

    constexpr double RECT_TOLERANCE = 0.01;

    // 数を返すだけの入口。高さは、幅で折り返した行の数から決める。
    struct FakeContent final : SDEngine::Scene::IUiContentProvider
    {
        float text_width = 0.0f;
        float line_height = 0.0f;
        std::optional<Vector2> image;

        float GetTextWidth(const SDEngine::Guid&, const Text&) override
        {
            return this->text_width;
        }

        float GetTextHeight(const SDEngine::Guid&, const Text&, float width) override
        {
            return width > 0.0f ? std::ceil(this->text_width / width) * this->line_height : 0.0f;
        }

        std::optional<Vector2> GetImageSize(const AssetRef& sprite) override
        {
            return sprite.guid == SDEngine::Guid{} ? std::nullopt : this->image;
        }
    };

    struct GroupFixture
    {
        SDEngine::Scene::Scene scene;
        UiLayoutSystem system;
        FakeContent content;
        uint32_t next_id = 1;

        GroupFixture()
        {
            this->scene.SetUiScreenSize(UiScreenSize{800, 600});
            SDEngine::Scene::SetUiContentProvider(&this->content);
        }

        ~GroupFixture()
        {
            SDEngine::Scene::SetUiContentProvider(nullptr);
        }

        GroupFixture(const GroupFixture&) = delete;
        GroupFixture& operator=(const GroupFixture&) = delete;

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

        Entity MakeCanvas()
        {
            Entity entity = this->Make();
            entity.Add(Canvas{});
            return entity;
        }

        // アンカーと Pivot が中央の要素。
        Entity MakeRect(Entity parent, Vector2 size)
        {
            Entity entity = this->Make(parent);
            entity.Add(RectTransform{.size_delta = size});
            return entity;
        }

        Entity MakeElement(Entity parent, Vector2 preferred, Vector2 min = {-1.0f, -1.0f})
        {
            Entity entity = this->MakeRect(parent, {100.0f, 100.0f});
            entity.Add(LayoutElement{.min_width = min.x,
                                     .min_height = min.y,
                                     .preferred_width = preferred.x,
                                     .preferred_height = preferred.y});
            return entity;
        }

        void Update()
        {
            this->system.Update(this->scene);
        }
    };

    LinearLayoutGroupSettings MakeSettings(LayoutChildAlignment alignment, bool control, bool expand, int32_t padding,
                                           float spacing)
    {
        LinearLayoutGroupSettings settings;
        settings.padding_left = padding;
        settings.padding_right = padding;
        settings.padding_top = padding;
        settings.padding_bottom = padding;
        settings.spacing = spacing;
        settings.child_alignment = alignment;
        settings.child_control_width = control;
        settings.child_control_height = control;
        settings.child_force_expand_width = expand;
        settings.child_force_expand_height = expand;
        return settings;
    }

    // 準備の既定: Padding は左 10、右 20、上 30、下 40。Spacing 5。
    LinearLayoutGroupSettings DefaultSettings(LayoutChildAlignment alignment, bool control = false, bool expand = false)
    {
        LinearLayoutGroupSettings settings = MakeSettings(alignment, control, expand, 0, 5.0f);
        settings.padding_left = 10;
        settings.padding_right = 20;
        settings.padding_top = 30;
        settings.padding_bottom = 40;
        return settings;
    }

    template <typename Group> void SetGroup(Entity entity, const LinearLayoutGroupSettings& settings)
    {
        Group group;
        static_cast<LinearLayoutGroupSettings&>(group) = settings;
        if (entity.Has<Group>())
        {
            entity.Get<Group>() = group;
        }
        else
        {
            entity.Add(group);
        }
    }

    struct Trio
    {
        Entity parent;
        std::array<Entity, 3> children;
    };

    // 親は 400 × 200。子の Size Delta は 50 × 20、60 × 40、70 × 30。Layout Element の Min は 20 × 10。
    template <typename Group>
    Trio MakeTrio(GroupFixture& fixture, const LinearLayoutGroupSettings& settings, bool with_elements = false)
    {
        const Entity canvas = fixture.MakeCanvas();
        const Entity parent = fixture.MakeRect(canvas, {400.0f, 200.0f});
        SetGroup<Group>(parent, settings);
        const std::array<Vector2, 3> sizes = {Vector2{50.0f, 20.0f}, Vector2{60.0f, 40.0f}, Vector2{70.0f, 30.0f}};
        const std::array<Vector2, 3> preferred = {Vector2{80.0f, 24.0f}, Vector2{90.0f, 44.0f}, Vector2{100.0f, 34.0f}};
        Trio trio{parent,
                  {fixture.MakeRect(parent, sizes[0]), fixture.MakeRect(parent, sizes[1]),
                   fixture.MakeRect(parent, sizes[2])}};
        if (with_elements)
        {
            for (size_t i = 0; i < 3; ++i)
            {
                trio.children[i].Add(LayoutElement{.min_width = 20.0f,
                                                   .min_height = 10.0f,
                                                   .preferred_width = preferred[i].x,
                                                   .preferred_height = preferred[i].y});
            }
        }
        return trio;
    }

    // 親の左上から見た四角。回転と拡大の無い要素だけで使う。
    struct Box
    {
        float left = 0.0f;
        float top = 0.0f;
        float width = 0.0f;
        float height = 0.0f;
    };

    Box GetBox(Entity entity, Entity parent)
    {
        REQUIRE(entity.Has<UiLayoutResult>());
        REQUIRE(parent.Has<UiLayoutResult>());
        const UiLayoutResult& own = entity.Read<UiLayoutResult>();
        const UiLayoutResult& outer = parent.Read<UiLayoutResult>();
        const float left = own.world._41 + own.rect.min.x;
        const float top = own.world._42 + own.rect.min.y + own.rect.size.y;
        const float outer_left = outer.world._41 + outer.rect.min.x;
        const float outer_top = outer.world._42 + outer.rect.min.y + outer.rect.size.y;
        return {left - outer_left, outer_top - top, own.rect.size.x, own.rect.size.y};
    }

    bool IsNear(float actual, float expected)
    {
        return std::abs(actual - expected) <= RECT_TOLERANCE;
    }

    void CheckBox(Entity entity, Entity parent, const Box& expected)
    {
        const Box box = GetBox(entity, parent);
        CAPTURE(box.left);
        CAPTURE(box.top);
        CAPTURE(box.width);
        CAPTURE(box.height);
        CHECK(IsNear(box.left, expected.left));
        CHECK(IsNear(box.top, expected.top));
        CHECK(IsNear(box.width, expected.width));
        CHECK(IsNear(box.height, expected.height));
    }

    struct Span
    {
        float start = 0.0f;
        float size = 0.0f;
    };

    void CheckX(Entity entity, Entity parent, Span expected)
    {
        const Box box = GetBox(entity, parent);
        CAPTURE(box.left);
        CAPTURE(box.width);
        CHECK(IsNear(box.left, expected.start));
        CHECK(IsNear(box.width, expected.size));
    }

    void CheckY(Entity entity, Entity parent, Span expected)
    {
        const Box box = GetBox(entity, parent);
        CAPTURE(box.top);
        CAPTURE(box.height);
        CHECK(IsNear(box.top, expected.start));
        CHECK(IsNear(box.height, expected.size));
    }

    struct Placed
    {
        SDEngine::Scene::UiRect rect;
        DirectX::XMFLOAT4X4 world;
    };

    Placed GetPlaced(Entity entity)
    {
        REQUIRE(entity.Has<UiLayoutResult>());
        return {entity.Read<UiLayoutResult>().rect, entity.Read<UiLayoutResult>().world};
    }

    bool HasSameBits(const Placed& a, const Placed& b)
    {
        return std::memcmp(&a.rect, &b.rect, sizeof(a.rect)) == 0 &&
               std::memcmp(&a.world, &b.world, sizeof(a.world)) == 0;
    }

    struct Nested
    {
        Entity root;
        Entity row;
        Entity e1;
        Entity inner;
        Entity t1;
        Entity t2;
        Entity e2;
    };

    // 縦の中に横、その中に縦の 3 段。
    Nested MakeNested(GroupFixture& fixture)
    {
        const Entity canvas = fixture.MakeCanvas();
        const Entity root = fixture.MakeRect(canvas, {300.0f, 300.0f});
        LinearLayoutGroupSettings root_settings = MakeSettings(LayoutChildAlignment::UpperLeft, true, false, 10, 10.0f);
        root_settings.child_force_expand_width = true;
        SetGroup<VerticalLayoutGroup>(root, root_settings);

        const Entity row = fixture.MakeRect(root, {100.0f, 100.0f});
        SetGroup<HorizontalLayoutGroup>(row, MakeSettings(LayoutChildAlignment::UpperLeft, true, false, 0, 5.0f));
        const Entity e1 = fixture.MakeElement(row, {40.0f, 20.0f});
        const Entity inner = fixture.MakeRect(row, {100.0f, 100.0f});
        SetGroup<VerticalLayoutGroup>(inner, MakeSettings(LayoutChildAlignment::UpperLeft, true, false, 5, 5.0f));
        const Entity t1 = fixture.MakeElement(inner, {60.0f, 30.0f});
        const Entity t2 = fixture.MakeElement(inner, {80.0f, 10.0f});
        const Entity e2 = fixture.MakeElement(root, {50.0f, 25.0f});
        return {root, row, e1, inner, t1, t2, e2};
    }

    void CheckNested(const Nested& nested)
    {
        CheckBox(nested.row, nested.root, {10.0f, 10.0f, 280.0f, 55.0f});
        CheckBox(nested.e1, nested.root, {10.0f, 10.0f, 40.0f, 20.0f});
        CheckBox(nested.inner, nested.root, {55.0f, 10.0f, 90.0f, 55.0f});
        CheckBox(nested.t1, nested.root, {60.0f, 15.0f, 60.0f, 30.0f});
        CheckBox(nested.t2, nested.root, {60.0f, 50.0f, 80.0f, 10.0f});
        CheckBox(nested.e2, nested.root, {10.0f, 75.0f, 280.0f, 25.0f});
    }
}

TEST_CASE("ui layout group: horizontal alignments")
{
    GroupFixture fixture;
    const Trio trio = MakeTrio<HorizontalLayoutGroup>(fixture, DefaultSettings(LayoutChildAlignment::UpperLeft));
    const float lefts[3][3] = {{10.0f, 65.0f, 130.0f}, {100.0f, 155.0f, 220.0f}, {190.0f, 245.0f, 310.0f}};
    const float tops[3][3] = {{30.0f, 30.0f, 30.0f}, {85.0f, 75.0f, 80.0f}, {140.0f, 120.0f, 130.0f}};
    const float widths[3] = {50.0f, 60.0f, 70.0f};
    const float heights[3] = {20.0f, 40.0f, 30.0f};
    for (uint32_t row = 0; row < 3; ++row)
    {
        for (uint32_t column = 0; column < 3; ++column)
        {
            CAPTURE(row);
            CAPTURE(column);
            trio.parent.Get<HorizontalLayoutGroup>().child_alignment =
                static_cast<LayoutChildAlignment>(row * 3 + column);
            fixture.Update();
            for (size_t i = 0; i < 3; ++i)
            {
                CAPTURE(i);
                CheckBox(trio.children[i], trio.parent, {lefts[column][i], tops[row][i], widths[i], heights[i]});
            }
        }
    }
}

TEST_CASE("ui layout group: vertical alignments")
{
    GroupFixture fixture;
    const Trio trio = MakeTrio<VerticalLayoutGroup>(fixture, DefaultSettings(LayoutChildAlignment::UpperLeft));
    const float lefts[3][3] = {{10.0f, 10.0f, 10.0f}, {170.0f, 165.0f, 160.0f}, {330.0f, 320.0f, 310.0f}};
    const float tops[3][3] = {{30.0f, 55.0f, 100.0f}, {45.0f, 70.0f, 115.0f}, {60.0f, 85.0f, 130.0f}};
    const float widths[3] = {50.0f, 60.0f, 70.0f};
    const float heights[3] = {20.0f, 40.0f, 30.0f};
    for (uint32_t row = 0; row < 3; ++row)
    {
        for (uint32_t column = 0; column < 3; ++column)
        {
            CAPTURE(row);
            CAPTURE(column);
            trio.parent.Get<VerticalLayoutGroup>().child_alignment =
                static_cast<LayoutChildAlignment>(row * 3 + column);
            fixture.Update();
            for (size_t i = 0; i < 3; ++i)
            {
                CAPTURE(i);
                CheckBox(trio.children[i], trio.parent, {lefts[column][i], tops[row][i], widths[i], heights[i]});
            }
        }
    }
}

TEST_CASE("ui layout group: control and expand combinations")
{
    struct Combination
    {
        bool control;
        bool expand;
        std::array<Span, 3> horizontal_x;
        std::array<Span, 3> horizontal_y;
        std::array<Span, 3> vertical_y;
        std::array<Span, 3> vertical_x;
    };
    const std::array<Combination, 4> combinations = {
        Combination{false,
                    false,
                    {Span{100.0f, 50.0f}, Span{155.0f, 60.0f}, Span{220.0f, 70.0f}},
                    {Span{85.0f, 20.0f}, Span{75.0f, 40.0f}, Span{80.0f, 30.0f}},
                    {Span{45.0f, 20.0f}, Span{70.0f, 40.0f}, Span{115.0f, 30.0f}},
                    {Span{170.0f, 50.0f}, Span{165.0f, 60.0f}, Span{160.0f, 70.0f}}},
        Combination{false,
                    true,
                    {Span{40.0f, 50.0f}, Span{155.0f, 60.0f}, Span{280.0f, 70.0f}},
                    {Span{85.0f, 20.0f}, Span{75.0f, 40.0f}, Span{80.0f, 30.0f}},
                    {Span{35.0f, 20.0f}, Span{70.0f, 40.0f}, Span{125.0f, 30.0f}},
                    {Span{170.0f, 50.0f}, Span{165.0f, 60.0f}, Span{160.0f, 70.0f}}},
        Combination{true,
                    false,
                    {Span{55.0f, 80.0f}, Span{140.0f, 90.0f}, Span{235.0f, 100.0f}},
                    {Span{83.0f, 24.0f}, Span{73.0f, 44.0f}, Span{78.0f, 34.0f}},
                    {Span{39.0f, 24.0f}, Span{68.0f, 44.0f}, Span{117.0f, 34.0f}},
                    {Span{155.0f, 80.0f}, Span{150.0f, 90.0f}, Span{145.0f, 100.0f}}},
        Combination{true,
                    true,
                    {Span{10.0f, 110.0f}, Span{125.0f, 120.0f}, Span{250.0f, 130.0f}},
                    {Span{30.0f, 130.0f}, Span{30.0f, 130.0f}, Span{30.0f, 130.0f}},
                    {Span{30.0f, 30.0f}, Span{65.0f, 50.0f}, Span{120.0f, 40.0f}},
                    {Span{10.0f, 370.0f}, Span{10.0f, 370.0f}, Span{10.0f, 370.0f}}},
    };
    for (const Combination& combination : combinations)
    {
        CAPTURE(combination.control);
        CAPTURE(combination.expand);
        const LinearLayoutGroupSettings settings =
            DefaultSettings(LayoutChildAlignment::MiddleCenter, combination.control, combination.expand);
        {
            GroupFixture fixture;
            const Trio trio = MakeTrio<HorizontalLayoutGroup>(fixture, settings, true);
            fixture.Update();
            for (size_t i = 0; i < 3; ++i)
            {
                CAPTURE(i);
                CheckX(trio.children[i], trio.parent, combination.horizontal_x[i]);
                CheckY(trio.children[i], trio.parent, combination.horizontal_y[i]);
            }
        }
        {
            GroupFixture fixture;
            const Trio trio = MakeTrio<VerticalLayoutGroup>(fixture, settings, true);
            fixture.Update();
            for (size_t i = 0; i < 3; ++i)
            {
                CAPTURE(i);
                CheckY(trio.children[i], trio.parent, combination.vertical_y[i]);
                CheckX(trio.children[i], trio.parent, combination.vertical_x[i]);
            }
        }
    }
}

TEST_CASE("ui layout group: control and expand are per axis")
{
    GroupFixture fixture;
    LinearLayoutGroupSettings settings = DefaultSettings(LayoutChildAlignment::MiddleCenter);
    settings.child_control_width = true;
    settings.child_force_expand_width = true;
    const Trio trio = MakeTrio<HorizontalLayoutGroup>(fixture, settings, true);
    fixture.Update();
    const std::array<Span, 3> expected_x = {Span{10.0f, 110.0f}, Span{125.0f, 120.0f}, Span{250.0f, 130.0f}};
    const std::array<Span, 3> expected_y = {Span{85.0f, 20.0f}, Span{75.0f, 40.0f}, Span{80.0f, 30.0f}};
    for (size_t i = 0; i < 3; ++i)
    {
        CAPTURE(i);
        CheckX(trio.children[i], trio.parent, expected_x[i]);
        CheckY(trio.children[i], trio.parent, expected_y[i]);
    }
}

TEST_CASE("ui layout group: short and spare width")
{
    GroupFixture fixture;
    const Entity canvas = fixture.MakeCanvas();
    const Entity parent = fixture.MakeRect(canvas, {100.0f, 100.0f});
    SetGroup<HorizontalLayoutGroup>(parent, MakeSettings(LayoutChildAlignment::UpperLeft, true, false, 0, 10.0f));
    const Entity a = fixture.MakeRect(parent, {100.0f, 100.0f});
    a.Add(LayoutElement{.min_width = 20.0f, .preferred_width = 100.0f, .flexible_width = 1.0f});
    const Entity b = fixture.MakeRect(parent, {100.0f, 100.0f});
    b.Add(LayoutElement{.min_width = 40.0f, .preferred_width = 60.0f, .flexible_width = 3.0f});

    struct Row
    {
        float parent_width;
        Span a;
        Span b;
    };
    const std::array<Row, 5> rows = {
        Row{50.0f, {0.0f, 20.0f}, {30.0f, 40.0f}}, Row{120.0f, {0.0f, 60.0f}, {70.0f, 50.0f}},
        Row{150.0f, {0.0f, 84.0f}, {94.0f, 56.0f}}, Row{170.0f, {0.0f, 100.0f}, {110.0f, 60.0f}},
        Row{250.0f, {0.0f, 120.0f}, {130.0f, 120.0f}}};
    for (const Row& row : rows)
    {
        CAPTURE(row.parent_width);
        parent.Get<RectTransform>().size_delta.x = row.parent_width;
        fixture.Update();
        CheckX(a, parent, row.a);
        CheckX(b, parent, row.b);
    }
}

TEST_CASE("ui layout group: cross axis keeps min when the parent is smaller")
{
    GroupFixture fixture;
    const Entity canvas = fixture.MakeCanvas();
    const Entity parent = fixture.MakeRect(canvas, {200.0f, 30.0f});
    LinearLayoutGroupSettings settings = MakeSettings(LayoutChildAlignment::MiddleCenter, false, false, 0, 0.0f);
    settings.child_control_height = true;
    SetGroup<HorizontalLayoutGroup>(parent, settings);
    const Entity child = fixture.MakeRect(parent, {100.0f, 100.0f});
    child.Add(LayoutElement{.min_height = 50.0f, .preferred_height = 60.0f});

    for (const bool expand : {true, false})
    {
        CAPTURE(expand);
        parent.Get<HorizontalLayoutGroup>().child_force_expand_height = expand;
        fixture.Update();
        CheckY(child, parent, {-10.0f, 50.0f});
    }
}

TEST_CASE("ui layout group: group on the root canvas uses the screen")
{
    GroupFixture fixture;
    fixture.scene.SetUiScreenSize(UiScreenSize{400, 200});
    const Entity canvas = fixture.MakeCanvas();
    SetGroup<HorizontalLayoutGroup>(canvas, DefaultSettings(LayoutChildAlignment::UpperLeft));
    const Entity a = fixture.MakeRect(canvas, {50.0f, 20.0f});
    const Entity b = fixture.MakeRect(canvas, {60.0f, 40.0f});
    const Entity c = fixture.MakeRect(canvas, {70.0f, 30.0f});
    fixture.Update();
    CheckBox(a, canvas, {10.0f, 30.0f, 50.0f, 20.0f});
    CheckBox(b, canvas, {65.0f, 30.0f, 60.0f, 40.0f});
    CheckBox(c, canvas, {130.0f, 30.0f, 70.0f, 30.0f});
}

TEST_CASE("ui layout group: group without a rect transform is ignored")
{
    GroupFixture fixture;
    const Entity canvas = fixture.MakeCanvas();
    const Entity plain = fixture.Make(canvas);
    SetGroup<HorizontalLayoutGroup>(plain, DefaultSettings(LayoutChildAlignment::LowerRight, true, true));
    const Entity a = fixture.MakeRect(plain, {50.0f, 20.0f});
    const Entity b = fixture.MakeRect(plain, {60.0f, 40.0f});
    fixture.Update();
    const Placed a_with = GetPlaced(a);
    const Placed b_with = GetPlaced(b);

    plain.Remove<HorizontalLayoutGroup>();
    fixture.Update();
    CHECK(HasSameBits(GetPlaced(a), a_with));
    CHECK(HasSameBits(GetPlaced(b), b_with));
    CHECK(a_with.rect.size == Vector2{50.0f, 20.0f});
}

TEST_CASE("ui layout group: layout element beats the content")
{
    GroupFixture fixture;
    fixture.content.text_width = 200.0f;
    const Entity canvas = fixture.MakeCanvas();
    const Entity parent = fixture.MakeRect(canvas, {400.0f, 100.0f});
    LinearLayoutGroupSettings settings = MakeSettings(LayoutChildAlignment::UpperLeft, false, false, 0, 0.0f);
    settings.child_control_width = true;
    SetGroup<HorizontalLayoutGroup>(parent, settings);
    const Entity child = fixture.MakeRect(parent, {100.0f, 100.0f});
    child.Add(Text{});
    child.Add(LayoutElement{.preferred_width = 50.0f});

    fixture.Update();
    CheckX(child, parent, {0.0f, 50.0f});

    child.Get<LayoutElement>().preferred_width = -1.0f;
    fixture.Update();
    CheckX(child, parent, {0.0f, 200.0f});

    child.Get<LayoutElement>().preferred_width = 50.0f;
    child.Get<LayoutElement>().enabled = false;
    fixture.Update();
    CheckX(child, parent, {0.0f, 200.0f});
}

TEST_CASE("ui layout group: preferred is never below min")
{
    GroupFixture fixture;
    const Entity canvas = fixture.MakeCanvas();
    const Entity parent = fixture.MakeRect(canvas, {300.0f, 100.0f});
    SetGroup<HorizontalLayoutGroup>(parent, MakeSettings(LayoutChildAlignment::UpperLeft, true, false, 0, 0.0f));
    const Entity child = fixture.MakeRect(parent, {100.0f, 100.0f});
    child.Add(LayoutElement{.min_width = 80.0f, .preferred_width = 30.0f});
    fixture.Update();
    CheckX(child, parent, {0.0f, 80.0f});
}

TEST_CASE("ui layout group: image reports its own size")
{
    GroupFixture fixture;
    fixture.content.image = Vector2{64.0f, 32.0f};
    const Entity canvas = fixture.MakeCanvas();
    const Entity parent = fixture.MakeRect(canvas, {400.0f, 200.0f});
    SetGroup<HorizontalLayoutGroup>(parent, MakeSettings(LayoutChildAlignment::UpperLeft, true, false, 0, 0.0f));
    const Entity child = fixture.MakeRect(parent, {100.0f, 100.0f});
    const AssetRef sprite{TestGuid(900), 0};
    child.Add(Image{.sprite = sprite});

    fixture.Update();
    CheckBox(child, parent, {0.0f, 0.0f, 64.0f, 32.0f});

    child.Get<Image>().type = ImageType::Filled;
    fixture.Update();
    CheckBox(child, parent, {0.0f, 0.0f, 64.0f, 32.0f});

    Image& image = child.Get<Image>();
    image.type = ImageType::Sliced;
    image.border_left = 10.0f;
    image.border_bottom = 20.0f;
    image.border_right = 30.0f;
    image.border_top = 40.0f;
    fixture.Update();
    CheckBox(child, parent, {0.0f, 0.0f, 40.0f, 60.0f});

    child.Get<Image>() = Image{};
    fixture.Update();
    CheckBox(child, parent, {0.0f, 0.0f, 0.0f, 0.0f});
}

TEST_CASE("ui layout group: three levels settle in one update")
{
    GroupFixture fixture;
    const Nested nested = MakeNested(fixture);
    fixture.Update();
    CheckNested(nested);

    const uint64_t layout_id = nested.t2.Read<UiLayoutResult>().layout_id;
    const uint64_t row_id = nested.row.Read<UiLayoutResult>().layout_id;
    fixture.Update();
    CHECK(nested.t2.Read<UiLayoutResult>().layout_id == layout_id);
    CHECK(nested.row.Read<UiLayoutResult>().layout_id == row_id);
    CheckNested(nested);
}

TEST_CASE("ui layout group: text height follows the assigned width")
{
    GroupFixture fixture;
    fixture.content.text_width = 300.0f;
    fixture.content.line_height = 20.0f;
    const Entity canvas = fixture.MakeCanvas();
    const Entity parent = fixture.MakeRect(canvas, {100.0f, 300.0f});
    LinearLayoutGroupSettings settings = MakeSettings(LayoutChildAlignment::UpperLeft, true, false, 0, 5.0f);
    settings.child_force_expand_width = true;
    SetGroup<VerticalLayoutGroup>(parent, settings);
    const Entity text = fixture.MakeRect(parent, {10.0f, 10.0f});
    text.Add(Text{});
    const Entity next = fixture.MakeElement(parent, {-1.0f, 25.0f});

    fixture.Update();
    CheckBox(text, parent, {0.0f, 0.0f, 100.0f, 60.0f});
    CheckY(next, parent, {65.0f, 25.0f});

    parent.Get<RectTransform>().size_delta.x = 150.0f;
    fixture.Update();
    CheckBox(text, parent, {0.0f, 0.0f, 150.0f, 40.0f});
    CheckY(next, parent, {45.0f, 25.0f});
}

TEST_CASE("ui layout group: ignored and inactive children are left out")
{
    GroupFixture fixture;
    const Trio trio = MakeTrio<HorizontalLayoutGroup>(fixture, DefaultSettings(LayoutChildAlignment::UpperLeft));
    const Entity b = trio.children[1];
    b.Add(LayoutElement{.ignore_layout = true});
    fixture.Update();
    CheckBox(trio.children[0], trio.parent, {10.0f, 30.0f, 50.0f, 20.0f});
    CheckBox(trio.children[2], trio.parent, {65.0f, 30.0f, 70.0f, 30.0f});
    CheckBox(b, trio.parent, {170.0f, 80.0f, 60.0f, 40.0f});

    b.Remove<LayoutElement>();
    fixture.Update();
    CheckBox(trio.children[2], trio.parent, {130.0f, 30.0f, 70.0f, 30.0f});

    b.Get<EntityInfo>().is_active = false;
    fixture.Update();
    CheckBox(trio.children[0], trio.parent, {10.0f, 30.0f, 50.0f, 20.0f});
    CheckBox(trio.children[2], trio.parent, {65.0f, 30.0f, 70.0f, 30.0f});
    CheckBox(b, trio.parent, {170.0f, 80.0f, 60.0f, 40.0f});
}

TEST_CASE("ui layout group: inactive parent still lays out")
{
    GroupFixture fixture;
    const Trio trio = MakeTrio<HorizontalLayoutGroup>(fixture, DefaultSettings(LayoutChildAlignment::MiddleCenter));
    trio.parent.Get<EntityInfo>().is_active = false;
    fixture.Update();
    CheckBox(trio.children[0], trio.parent, {100.0f, 85.0f, 50.0f, 20.0f});
    CheckBox(trio.children[1], trio.parent, {155.0f, 75.0f, 60.0f, 40.0f});
    CheckBox(trio.children[2], trio.parent, {220.0f, 80.0f, 70.0f, 30.0f});
    CHECK(!trio.children[0].Read<UiLayoutResult>().visible);
}

TEST_CASE("ui layout group: digest and saved values are unchanged")
{
    GroupFixture fixture;
    const Nested nested = MakeNested(fixture);
    const RectTransform rect_before = nested.t1.Read<RectTransform>();
    const Transform transform_before = nested.t1.Read<Transform>();
    const auto digest_before = SDEngine::Scene::ComputeSceneDigest(fixture.scene);

    fixture.Update();
    fixture.Update();
    CheckNested(nested);

    const RectTransform& rect_after = nested.t1.Read<RectTransform>();
    CHECK(rect_after.anchor_min == rect_before.anchor_min);
    CHECK(rect_after.anchor_max == rect_before.anchor_max);
    CHECK(rect_after.anchored_position == rect_before.anchored_position);
    CHECK(rect_after.size_delta == rect_before.size_delta);
    CHECK(rect_after.pivot == rect_before.pivot);
    const Transform& transform_after = nested.t1.Read<Transform>();
    CHECK(transform_after.local_position == transform_before.local_position);
    CHECK(transform_after.local_rotation == transform_before.local_rotation);
    CHECK(transform_after.local_scale == transform_before.local_scale);
    CHECK(SDEngine::Scene::ComputeSceneDigest(fixture.scene) == digest_before);
}

TEST_CASE("ui layout group: disabled group uses the anchors")
{
    GroupFixture fixture;
    LinearLayoutGroupSettings settings = DefaultSettings(LayoutChildAlignment::UpperLeft, true, true);
    settings.enabled = false;
    const Trio trio = MakeTrio<HorizontalLayoutGroup>(fixture, settings);
    fixture.Update();
    CheckBox(trio.children[0], trio.parent, {175.0f, 90.0f, 50.0f, 20.0f});
    CheckBox(trio.children[1], trio.parent, {170.0f, 80.0f, 60.0f, 40.0f});
}

TEST_CASE("ui layout group: runs while stopped")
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

    GroupFixture fixture;
    const Trio trio = MakeTrio<HorizontalLayoutGroup>(fixture, DefaultSettings(LayoutChildAlignment::UpperLeft));
    runner.Run(fixture.scene, false);
    CheckBox(trio.children[1], trio.parent, {65.0f, 30.0f, 60.0f, 40.0f});
}

TEST_CASE("ui layout group: anchors only canvas is bitwise unchanged")
{
    GroupFixture fixture;
    const Entity canvas = fixture.MakeCanvas();
    const Entity outer = fixture.Make(canvas);
    outer.Add(RectTransform{.anchor_min = {0.1f, 0.2f},
                            .anchor_max = {0.7f, 0.9f},
                            .anchored_position = {3.0f, 4.0f},
                            .size_delta = {-7.0f, 5.0f},
                            .pivot = {0.3f, 0.6f}});
    const Entity inner = fixture.MakeRect(outer, {33.0f, 17.0f});
    fixture.Update();
    const Placed outer_before = GetPlaced(outer);
    const Placed inner_before = GetPlaced(inner);

    const Entity panel = fixture.MakeRect(canvas, {400.0f, 200.0f});
    SetGroup<HorizontalLayoutGroup>(panel, DefaultSettings(LayoutChildAlignment::MiddleCenter, true, true));
    const Entity child = fixture.MakeRect(panel, {50.0f, 20.0f});
    fixture.Update();
    CHECK(HasSameBits(GetPlaced(outer), outer_before));
    CHECK(HasSameBits(GetPlaced(inner), inner_before));
    CheckBox(child, panel, {10.0f, 30.0f, 370.0f, 130.0f});
}

TEST_CASE("ui layout group: invalid values stay finite")
{
    GroupFixture fixture;
    const Entity canvas = fixture.MakeCanvas();
    const Entity parent = fixture.MakeRect(canvas, {0.0f, 0.0f});
    LinearLayoutGroupSettings settings =
        MakeSettings(LayoutChildAlignment::LowerRight, true, true, 0, std::numeric_limits<float>::quiet_NaN());
    settings.padding_left = -1000;
    SetGroup<HorizontalLayoutGroup>(parent, settings);
    const Entity a = fixture.MakeRect(parent, {10.0f, 10.0f});
    a.Add(LayoutElement{.min_width = std::numeric_limits<float>::quiet_NaN(),
                        .preferred_width = std::numeric_limits<float>::infinity(),
                        .preferred_height = std::numeric_limits<float>::infinity(),
                        .flexible_width = std::numeric_limits<float>::infinity()});
    fixture.MakeRect(parent, {10.0f, 10.0f});
    const Entity empty = fixture.MakeRect(canvas, {0.0f, 0.0f});
    SetGroup<VerticalLayoutGroup>(empty, settings);

    fixture.Update();

    uint32_t count = 0;
    fixture.scene.ForEach<UiLayoutResult>([&count](Entity entity) {
        const UiLayoutResult& result = entity.Read<UiLayoutResult>();
        ++count;
        CHECK(std::isfinite(result.rect.min.x));
        CHECK(std::isfinite(result.rect.min.y));
        CHECK(std::isfinite(result.rect.size.x));
        CHECK(std::isfinite(result.rect.size.y));
        CHECK(std::isfinite(result.world._41));
        CHECK(std::isfinite(result.world._42));
    });
    CHECK(count == 5);
}

TEST_CASE("ui layout group: ten thousand levels deep")
{
    GroupFixture fixture;
    const int depth = 10000;
    std::vector<Entity> chain;
    chain.reserve(depth + 1);
    chain.push_back(fixture.MakeCanvas());
    for (int level = 0; level < depth; ++level)
    {
        Entity child = fixture.Make();
        child.Add(RectTransform{.size_delta = {100.0f, 100.0f}});
        SetGroup<HorizontalLayoutGroup>(child, MakeSettings(LayoutChildAlignment::UpperLeft, true, true, 0, 0.0f));
        chain.push_back(child);
    }
    // SetParent は、親から根まで上って輪を調べる。根の側から付けると、上る回数が深さの 2 乗になる。
    // 葉の側から付けると、親にまだ親が無いので、1 回で済む。
    for (int level = depth; level > 0; --level)
    {
        REQUIRE(fixture.scene.SetParent(chain[level], chain[level - 1], 0).has_value());
    }
    const Entity parent = chain.back();
    fixture.Update();
    REQUIRE(parent.Has<UiLayoutResult>());
    CHECK(std::isfinite(parent.Read<UiLayoutResult>().rect.size.x));
}

TEST_CASE("ui layout group: steady frame does not allocate")
{
    GroupFixture fixture;
    fixture.content.text_width = 120.0f;
    fixture.content.line_height = 20.0f;
    const Nested nested = MakeNested(fixture);
    const Entity text = fixture.MakeRect(nested.inner, {10.0f, 10.0f});
    text.Add(Text{});

    for (int frame = 0; frame < 3; ++frame)
    {
        fixture.Update();
    }
    const uint64_t layout_id = text.Read<UiLayoutResult>().layout_id;
    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    fixture.Update();
    CHECK(SDEngine::Tests::GetThreadAllocationCount() - before == 0);
    CHECK(text.Read<UiLayoutResult>().layout_id == layout_id);
    CHECK(text.Read<UiLayoutResult>().rect.size.x > 0.0f);
}

TEST_CASE("ui components: layout group and element round trip")
{
    const auto& components = SDEngine::Scene::ComponentRegistry::Get();
    for (const char* name : {"HorizontalLayoutGroup", "VerticalLayoutGroup", "LayoutElement"})
    {
        CAPTURE(name);
        REQUIRE(components.Find(name).has_value());
    }
    const LinearLayoutGroupSettings defaults;
    CHECK(defaults.enabled);
    CHECK(!defaults.child_control_width);
    CHECK(!defaults.child_control_height);
    CHECK(defaults.child_force_expand_width);
    CHECK(defaults.child_force_expand_height);
    CHECK(LayoutElement{}.preferred_width == -1.0f);

    SDEngine::Scene::Scene scene;
    const SDEngine::Guid guid = TestGuid(1);
    Entity entity = *scene.CreateEntity(guid);
    entity.Add(EntityInfo{.name = "ui"});
    entity.Add(Transform{});
    entity.Add(RectTransform{});

    LinearLayoutGroupSettings settings;
    settings.enabled = false;
    settings.padding_left = 1;
    settings.padding_right = 2;
    settings.padding_top = 3;
    settings.padding_bottom = -4;
    settings.spacing = 5.5f;
    settings.child_alignment = LayoutChildAlignment::LowerCenter;
    settings.child_control_width = true;
    settings.child_control_height = true;
    settings.child_force_expand_width = false;
    settings.child_force_expand_height = false;
    SetGroup<HorizontalLayoutGroup>(entity, settings);
    LinearLayoutGroupSettings vertical_settings = settings;
    vertical_settings.enabled = true;
    vertical_settings.padding_left = 7;
    vertical_settings.child_alignment = LayoutChildAlignment::MiddleRight;
    vertical_settings.child_control_height = false;
    SetGroup<VerticalLayoutGroup>(entity, vertical_settings);
    const LayoutElement element{.enabled = false,
                                .ignore_layout = true,
                                .min_width = 1.0f,
                                .min_height = 2.0f,
                                .preferred_width = 3.0f,
                                .preferred_height = 4.0f,
                                .flexible_width = 5.0f,
                                .flexible_height = 6.0f};
    entity.Add(element);

    const auto text = SDEngine::Scene::WriteSceneYaml(scene);
    REQUIRE(text.has_value());
    CAPTURE(*text);
    for (const char* name : {"HorizontalLayoutGroup",
                             "VerticalLayoutGroup",
                             "LayoutElement",
                             "m_Enabled:",
                             "m_PaddingLeft:",
                             "m_PaddingRight:",
                             "m_PaddingTop:",
                             "m_PaddingBottom:",
                             "m_Spacing:",
                             "m_ChildAlignment:",
                             "m_ChildControlWidth:",
                             "m_ChildControlHeight:",
                             "m_ChildForceExpandWidth:",
                             "m_ChildForceExpandHeight:",
                             "m_IgnoreLayout:",
                             "m_MinWidth:",
                             "m_MinHeight:",
                             "m_PreferredWidth:",
                             "m_PreferredHeight:",
                             "m_FlexibleWidth:",
                             "m_FlexibleHeight:"})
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
    REQUIRE(loaded_entity->Has<HorizontalLayoutGroup>());
    REQUIRE(loaded_entity->Has<VerticalLayoutGroup>());
    REQUIRE(loaded_entity->Has<LayoutElement>());

    const auto check_settings = [](const LinearLayoutGroupSettings& actual, const LinearLayoutGroupSettings& expected) {
        CHECK(actual.enabled == expected.enabled);
        CHECK(actual.padding_left == expected.padding_left);
        CHECK(actual.padding_right == expected.padding_right);
        CHECK(actual.padding_top == expected.padding_top);
        CHECK(actual.padding_bottom == expected.padding_bottom);
        CHECK(actual.spacing == expected.spacing);
        CHECK(actual.child_alignment == expected.child_alignment);
        CHECK(actual.child_control_width == expected.child_control_width);
        CHECK(actual.child_control_height == expected.child_control_height);
        CHECK(actual.child_force_expand_width == expected.child_force_expand_width);
        CHECK(actual.child_force_expand_height == expected.child_force_expand_height);
    };
    check_settings(loaded_entity->Read<HorizontalLayoutGroup>(), settings);
    check_settings(loaded_entity->Read<VerticalLayoutGroup>(), vertical_settings);
    const LayoutElement& loaded_element = loaded_entity->Read<LayoutElement>();
    CHECK(loaded_element.enabled == element.enabled);
    CHECK(loaded_element.ignore_layout == element.ignore_layout);
    CHECK(loaded_element.min_width == element.min_width);
    CHECK(loaded_element.min_height == element.min_height);
    CHECK(loaded_element.preferred_width == element.preferred_width);
    CHECK(loaded_element.preferred_height == element.preferred_height);
    CHECK(loaded_element.flexible_width == element.flexible_width);
    CHECK(loaded_element.flexible_height == element.flexible_height);
}

// 並べる部品が決めた値の印と、Inspector に出す値。
namespace
{
    using SDEngine::Scene::ContentFitMode;
    using SDEngine::Scene::ContentSizeFitter;
    using SDEngine::Scene::GridLayoutGroup;
    using SDEngine::Scene::UiDrivenFlags;

    constexpr UiDrivenFlags DRIVEN_POSITION = UiDrivenFlags::PositionX | UiDrivenFlags::PositionY;

    void CheckVector(const Vector2& actual, const Vector2& expected)
    {
        CHECK(std::abs(actual.x - expected.x) <= RECT_TOLERANCE);
        CHECK(std::abs(actual.y - expected.y) <= RECT_TOLERANCE);
    }

    // 既定の親（400 × 200、Padding は左 10、右 20、上 30、下 40）の縦の Layout Group と、50 × 20 の子 A。
    struct DrivenPair
    {
        Entity parent;
        Entity child;
    };

    DrivenPair MakeDrivenPair(GroupFixture& fixture, bool control_width)
    {
        LinearLayoutGroupSettings settings = DefaultSettings(LayoutChildAlignment::UpperLeft);
        settings.child_control_width = control_width;
        settings.child_force_expand_width = control_width;
        const Entity canvas = fixture.MakeCanvas();
        const Entity parent = fixture.MakeRect(canvas, {400.0f, 200.0f});
        SetGroup<VerticalLayoutGroup>(parent, settings);
        return {parent, fixture.MakeRect(parent, {50.0f, 20.0f})};
    }

    // 親いっぱいに伸びて、左右を 20 ずつ空ける要素。
    Entity MakeStretched(GroupFixture& fixture, Entity parent)
    {
        Entity entity = fixture.Make(parent);
        entity.Add(RectTransform{.anchor_min = {0.0f, 0.0f}, .anchor_max = {1.0f, 1.0f}, .size_delta = {-40.0f, 0.0f}});
        return entity;
    }
}

TEST_CASE("ui layout group: driven flags")
{
    GroupFixture fixture;
    const DrivenPair pair = MakeDrivenPair(fixture, true);
    Entity ignored = fixture.MakeRect(pair.parent, {50.0f, 20.0f});
    ignored.Add(LayoutElement{.ignore_layout = true});
    const Entity grid = fixture.MakeRect(pair.parent, {300.0f, 100.0f});
    Entity grid_entity = grid;
    grid_entity.Add(GridLayoutGroup{});
    const Entity cell = fixture.MakeRect(grid, {10.0f, 10.0f});
    // 高さだけを合わせる。親の縦の Layout Group は、高さを決めない。
    Entity fitted = fixture.MakeElement(pair.parent, {80.0f, 20.0f});
    fitted.Get<RectTransform>().size_delta = {50.0f, 20.0f};

    fixture.Update();
    CHECK(pair.child.Read<UiLayoutResult>().driven == (DRIVEN_POSITION | UiDrivenFlags::Width));
    CHECK(cell.Read<UiLayoutResult>().driven == (DRIVEN_POSITION | UiDrivenFlags::Width | UiDrivenFlags::Height));
    CHECK(ignored.Read<UiLayoutResult>().driven == UiDrivenFlags::None);
    CHECK(pair.parent.Read<UiLayoutResult>().driven == UiDrivenFlags::None);
    CHECK(fitted.Read<UiLayoutResult>().driven == (DRIVEN_POSITION | UiDrivenFlags::Width));

    // 合わせた高さが今と同じなので、四角は変わらず、印だけが変わる。
    const uint64_t layout_id = fitted.Read<UiLayoutResult>().layout_id;
    fitted.Add(ContentSizeFitter{.vertical_fit = ContentFitMode::PreferredSize});
    fixture.Update();
    CHECK(fitted.Read<UiLayoutResult>().driven == (DRIVEN_POSITION | UiDrivenFlags::Width | UiDrivenFlags::Height));
    CHECK(fitted.Read<UiLayoutResult>().layout_id == layout_id);
}

TEST_CASE("ui layout group: driven values")
{
    SUBCASE("position only")
    {
        GroupFixture fixture;
        DrivenPair pair = MakeDrivenPair(fixture, false);
        pair.child.Get<RectTransform>().anchored_position = {7.0f, 9.0f};
        fixture.Update();
        const UiLayoutResult first = pair.child.Read<UiLayoutResult>();
        CheckVector(first.driven_anchored_position, {35.0f, -40.0f});
        CheckVector(first.driven_size_delta, {50.0f, 20.0f});
        CheckVector(first.parent_size, {400.0f, 200.0f});

        // 保存した位置は、並べる計算に使わない。四角が同じなので、番号も同じ。
        pair.child.Get<RectTransform>().anchored_position = {70.0f, 90.0f};
        fixture.Update();
        CheckVector(pair.child.Read<UiLayoutResult>().driven_anchored_position, {35.0f, -40.0f});
        CHECK(pair.child.Read<UiLayoutResult>().layout_id == first.layout_id);
    }
    SUBCASE("position and width")
    {
        GroupFixture fixture;
        const DrivenPair pair = MakeDrivenPair(fixture, true);
        fixture.Update();
        CheckVector(pair.child.Read<UiLayoutResult>().driven_anchored_position, {195.0f, -40.0f});
        CheckVector(pair.child.Read<UiLayoutResult>().driven_size_delta, {370.0f, 20.0f});
    }
    SUBCASE("fitted width under stretched anchors")
    {
        GroupFixture fixture;
        const Entity parent = fixture.MakeRect(fixture.MakeCanvas(), {200.0f, 100.0f});
        Entity child = fixture.Make(parent);
        child.Add(RectTransform{.anchor_min = {0.0f, 0.5f},
                                .anchor_max = {1.0f, 0.5f},
                                .anchored_position = {0.0f, 3.0f},
                                .size_delta = {0.0f, 30.0f}});
        child.Add(LayoutElement{.preferred_width = 120.0f});
        child.Add(ContentSizeFitter{.horizontal_fit = ContentFitMode::PreferredSize});
        fixture.Update();
        const UiLayoutResult& result = child.Read<UiLayoutResult>();
        CHECK(result.driven == UiDrivenFlags::Width);
        CheckVector(result.driven_size_delta, {-80.0f, 30.0f});
        CheckVector(result.driven_anchored_position, {0.0f, 3.0f});
    }
}

TEST_CASE("ui layout group: driven parent size")
{
    SUBCASE("driven width reaches the grandchild")
    {
        GroupFixture fixture;
        const DrivenPair pair = MakeDrivenPair(fixture, true);
        const Entity stretched = MakeStretched(fixture, pair.child);
        const Entity inner = fixture.MakeRect(stretched, {100.0f, 100.0f});
        fixture.Update();

        const UiLayoutResult& first = stretched.Read<UiLayoutResult>();
        CHECK(first.driven == UiDrivenFlags::None);
        CHECK(first.is_parent_size_driven);
        CheckVector(first.parent_size, {370.0f, 20.0f});
        CheckVector(first.driven_anchored_position, {0.0f, 0.0f});
        CheckVector(first.driven_size_delta, {-40.0f, 0.0f});
        const UiLayoutResult& second = inner.Read<UiLayoutResult>();
        CHECK(second.driven == UiDrivenFlags::None);
        CHECK(second.is_parent_size_driven);
        CheckVector(second.parent_size, {330.0f, 20.0f});
        CHECK_FALSE(pair.child.Read<UiLayoutResult>().is_parent_size_driven);
    }
    SUBCASE("position only parent does not count")
    {
        GroupFixture fixture;
        const DrivenPair pair = MakeDrivenPair(fixture, false);
        const Entity stretched = MakeStretched(fixture, pair.child);
        fixture.Update();
        CHECK_FALSE(stretched.Read<UiLayoutResult>().is_parent_size_driven);
        CheckVector(stretched.Read<UiLayoutResult>().parent_size, {50.0f, 20.0f});
    }
}
