#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "Common/AllocationCounter.h"
#include "Common/TestGuid.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/EntityInfo.h"
#include "Scene/Hierarchy.h"
#include "Scene/Scene.h"
#include "Scene/SceneLoader.h"
#include "Scene/SceneWriter.h"
#include "Scene/Transform.h"
#include "Scene/UI/Canvas.h"
#include "Scene/UI/ContentSizeFitter.h"
#include "Scene/UI/GridLayoutMath.h"
#include "Scene/UI/LayoutElement.h"
#include "Scene/UI/LayoutGroup.h"
#include "Scene/UI/RectTransform.h"
#include "Scene/UI/UiLayoutResult.h"
#include "Scene/UI/UiLayoutSystem.h"

// Grid Layout Group。期待値は、並べ方の規則から手で計算した値。規則は、Unity
// 6000.6.10f1（uGUI 2.6.0）で測った配置と合う。
namespace
{
    using SDEngine::Vector2;
    using SDEngine::Scene::Canvas;
    using SDEngine::Scene::ComputeGridCells;
    using SDEngine::Scene::ContentFitMode;
    using SDEngine::Scene::ContentSizeFitter;
    using SDEngine::Scene::Entity;
    using SDEngine::Scene::EntityInfo;
    using SDEngine::Scene::GetGridCellOffset;
    using SDEngine::Scene::GridAxis;
    using SDEngine::Scene::GridCells;
    using SDEngine::Scene::GridConstraint;
    using SDEngine::Scene::GridCorner;
    using SDEngine::Scene::GridLayoutGroup;
    using SDEngine::Scene::HorizontalLayoutGroup;
    using SDEngine::Scene::LayoutChildAlignment;
    using SDEngine::Scene::LayoutElement;
    using SDEngine::Scene::RectTransform;
    using SDEngine::Scene::SumGridHeight;
    using SDEngine::Scene::SumGridWidth;
    using SDEngine::Scene::Transform;
    using SDEngine::Scene::UiAxisSizes;
    using SDEngine::Scene::UiLayoutResult;
    using SDEngine::Scene::UiLayoutSystem;
    using SDEngine::Scene::UiScreenSize;
    using SDEngine::Scene::VerticalLayoutGroup;
    using SDEngine::Tests::TestGuid;

    constexpr float TOLERANCE = 0.01f;
    constexpr Vector2 PARENT_SIZE{200.0f, 150.0f};

    bool IsNear(float actual, float expected)
    {
        return std::abs(actual - expected) <= TOLERANCE;
    }

    GridLayoutGroup DefaultGrid()
    {
        GridLayoutGroup grid;
        grid.padding_left = 10;
        grid.padding_right = 20;
        grid.padding_top = 30;
        grid.padding_bottom = 40;
        grid.cell_size = {40.0f, 30.0f};
        grid.spacing = {10.0f, 5.0f};
        return grid;
    }

    GridLayoutGroup UnpaddedGrid(GridAxis axis, GridConstraint constraint, int32_t count)
    {
        GridLayoutGroup grid;
        grid.cell_size = {40.0f, 30.0f};
        grid.spacing = {10.0f, 5.0f};
        grid.start_axis = axis;
        grid.constraint = constraint;
        grid.constraint_count = count;
        return grid;
    }

    struct GridFixture
    {
        SDEngine::Scene::Scene scene;
        UiLayoutSystem system;
        uint32_t next_id = 1;

        GridFixture()
        {
            this->scene.SetUiScreenSize(UiScreenSize{800, 600});
        }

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

        Entity MakeRect(Entity parent, Vector2 size, Vector2 pivot = {0.5f, 0.5f})
        {
            Entity entity = this->Make(parent);
            entity.Add(RectTransform{.size_delta = size, .pivot = pivot});
            return entity;
        }

        // 大きさと Pivot は、Cell Size を使わない実装が落ちるように、わざとばらばらにする。
        std::vector<Entity> MakeCells(Entity parent, uint32_t count)
        {
            constexpr std::array<Vector2, 5> PIVOTS = {Vector2{0.0f, 0.0f}, Vector2{1.0f, 1.0f}, Vector2{0.25f, 0.75f},
                                                       Vector2{0.5f, 0.5f}, Vector2{1.0f, 0.0f}};
            std::vector<Entity> cells;
            for (uint32_t i = 0; i < count; ++i)
            {
                cells.push_back(this->MakeRect(parent, {70.0f, 20.0f}, PIVOTS[i % PIVOTS.size()]));
                if (i == 2)
                {
                    cells.back().Add(LayoutElement{
                        .min_width = 55.0f, .min_height = 45.0f, .preferred_width = 90.0f, .preferred_height = 60.0f});
                }
            }
            return cells;
        }

        void Update()
        {
            this->system.Update(this->scene);
        }
    };

    struct GridScene
    {
        Entity parent;
        std::vector<Entity> cells;
    };

    GridScene MakeGrid(GridFixture& fixture, const GridLayoutGroup& grid, uint32_t count = 5,
                       Vector2 size = PARENT_SIZE)
    {
        const Entity parent = fixture.MakeRect(fixture.MakeCanvas(), size);
        parent.Add(grid);
        return {parent, fixture.MakeCells(parent, count)};
    }

    struct Box
    {
        float left = 0.0f;
        float top = 0.0f;
        float width = 0.0f;
        float height = 0.0f;
    };

    // 親の左上から見た四角。回転と拡大の無い要素だけで使う。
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

    void CheckCells(const GridScene& scene, std::span<const Vector2> expected, Vector2 size = {40.0f, 30.0f})
    {
        REQUIRE(scene.cells.size() == expected.size());
        for (size_t i = 0; i < expected.size(); ++i)
        {
            const Box box = GetBox(scene.cells[i], scene.parent);
            CAPTURE(i);
            CAPTURE(box.left);
            CAPTURE(box.top);
            CAPTURE(box.width);
            CAPTURE(box.height);
            CHECK(IsNear(box.left, expected[i].x));
            CHECK(IsNear(box.top, expected[i].y));
            CHECK(IsNear(box.width, size.x));
            CHECK(IsNear(box.height, size.y));
        }
    }

    struct GridShape
    {
        uint32_t columns = 0;
        uint32_t rows = 0;
    };

    // 同じ入力を、関数とシーンの両方で確かめる。
    void CheckBoth(const GridLayoutGroup& grid, GridShape shape, std::span<const Vector2> expected,
                   Vector2 cell_size = {40.0f, 30.0f})
    {
        const uint32_t count = static_cast<uint32_t>(expected.size());
        const GridCells cells = ComputeGridCells(grid, count, PARENT_SIZE);
        CHECK(cells.columns == shape.columns);
        CHECK(cells.rows == shape.rows);
        CHECK(cells.child_count == count);
        for (uint32_t i = 0; i < count; ++i)
        {
            const Vector2 offset = GetGridCellOffset(grid, cells, i);
            CAPTURE(i);
            CAPTURE(offset.x);
            CAPTURE(offset.y);
            CHECK(IsNear(offset.x, expected[i].x));
            CHECK(IsNear(offset.y, expected[i].y));
        }

        GridFixture fixture;
        const GridScene scene = MakeGrid(fixture, grid, count);
        fixture.Update();
        CheckCells(scene, expected, cell_size);
    }

    void CheckSizes(const UiAxisSizes& actual, float min, float preferred)
    {
        CAPTURE(actual.min);
        CAPTURE(actual.preferred);
        CHECK(IsNear(actual.min, min));
        CHECK(IsNear(actual.preferred, preferred));
        CHECK(actual.flexible <= 0.0f);
    }

    const std::array<Vector2, 5> UPPER_LEFT_CELLS = {
        {{10.0f, 30.0f}, {60.0f, 30.0f}, {110.0f, 30.0f}, {10.0f, 65.0f}, {60.0f, 65.0f}}};
}

TEST_CASE("ui grid: corners and axes")
{
    struct Case
    {
        GridAxis axis;
        GridCorner corner;
        std::array<Vector2, 5> expected;
    };
    const std::array<Case, 8> cases = {{
        {GridAxis::Horizontal, GridCorner::UpperLeft, UPPER_LEFT_CELLS},
        {GridAxis::Horizontal, GridCorner::UpperRight, {{{110, 30}, {60, 30}, {10, 30}, {110, 65}, {60, 65}}}},
        {GridAxis::Horizontal, GridCorner::LowerLeft, {{{10, 65}, {60, 65}, {110, 65}, {10, 30}, {60, 30}}}},
        {GridAxis::Horizontal, GridCorner::LowerRight, {{{110, 65}, {60, 65}, {10, 65}, {110, 30}, {60, 30}}}},
        {GridAxis::Vertical, GridCorner::UpperLeft, {{{10, 30}, {10, 65}, {60, 30}, {60, 65}, {110, 30}}}},
        {GridAxis::Vertical, GridCorner::UpperRight, {{{110, 30}, {110, 65}, {60, 30}, {60, 65}, {10, 30}}}},
        {GridAxis::Vertical, GridCorner::LowerLeft, {{{10, 65}, {10, 30}, {60, 65}, {60, 30}, {110, 65}}}},
        {GridAxis::Vertical, GridCorner::LowerRight, {{{110, 65}, {110, 30}, {60, 65}, {60, 30}, {10, 65}}}},
    }};
    GridFixture fixture;
    const GridScene scene = MakeGrid(fixture, DefaultGrid());
    for (const Case& test : cases)
    {
        CAPTURE(static_cast<uint32_t>(test.axis));
        CAPTURE(static_cast<uint32_t>(test.corner));
        scene.parent.Get<GridLayoutGroup>().start_axis = test.axis;
        scene.parent.Get<GridLayoutGroup>().start_corner = test.corner;
        fixture.Update();
        CheckCells(scene, test.expected);
    }
}

TEST_CASE("ui grid: disabled grid uses the anchors")
{
    GridFixture fixture;
    GridLayoutGroup grid = DefaultGrid();
    grid.enabled = false;
    const GridScene scene = MakeGrid(fixture, grid);
    fixture.Update();
    const std::array<Vector2, 5> anchored = {{{100, 55}, {30, 75}, {82.5f, 70}, {65, 65}, {30, 55}}};
    CheckCells(scene, anchored, {70.0f, 20.0f});

    scene.parent.Get<GridLayoutGroup>().enabled = true;
    fixture.Update();
    CheckCells(scene, UPPER_LEFT_CELLS);
}

TEST_CASE("ui grid: first enabled group wins")
{
    const auto make_linear = []<typename Group>(bool enabled) {
        Group group;
        group.enabled = enabled;
        group.padding_left = 10;
        group.padding_right = 20;
        group.padding_top = 30;
        group.padding_bottom = 40;
        group.spacing = 5.0f;
        group.child_force_expand_width = false;
        group.child_force_expand_height = false;
        return group;
    };
    GridFixture fixture;
    const GridScene scene = MakeGrid(fixture, DefaultGrid());

    scene.parent.Add(make_linear.operator()<HorizontalLayoutGroup>(true));
    fixture.Update();
    const std::array<Vector2, 5> row = {{{10, 30}, {85, 30}, {160, 30}, {235, 30}, {310, 30}}};
    CheckCells(scene, row, {70.0f, 20.0f});

    scene.parent.Get<HorizontalLayoutGroup>().enabled = false;
    scene.parent.Add(make_linear.operator()<VerticalLayoutGroup>(true));
    fixture.Update();
    const std::array<Vector2, 5> column = {{{10, 30}, {10, 55}, {10, 80}, {10, 105}, {10, 130}}};
    CheckCells(scene, column, {70.0f, 20.0f});

    scene.parent.Get<VerticalLayoutGroup>().enabled = false;
    fixture.Update();
    CheckCells(scene, UPPER_LEFT_CELLS);
}

TEST_CASE("ui grid: child alignment moves the whole grid")
{
    GridFixture fixture;
    const GridScene scene = MakeGrid(fixture, DefaultGrid());
    scene.parent.Get<GridLayoutGroup>().child_alignment = LayoutChildAlignment::MiddleCenter;
    fixture.Update();
    const std::array<Vector2, 5> middle = {{{25, 37.5f}, {75, 37.5f}, {125, 37.5f}, {25, 72.5f}, {75, 72.5f}}};
    CheckCells(scene, middle);

    scene.parent.Get<GridLayoutGroup>().child_alignment = LayoutChildAlignment::LowerRight;
    fixture.Update();
    const std::array<Vector2, 5> lower = {{{40, 45}, {90, 45}, {140, 45}, {40, 80}, {90, 80}}};
    CheckCells(scene, lower);
}

TEST_CASE("ui grid: constraints decide columns and rows")
{
    const std::array<Vector2, 7> four_columns = {{{0, 0}, {50, 0}, {100, 0}, {150, 0}, {0, 35}, {50, 35}, {100, 35}}};
    const std::array<Vector2, 7> three_columns = {{{0, 0}, {50, 0}, {100, 0}, {0, 35}, {50, 35}, {100, 35}, {0, 70}}};
    CheckBoth(UnpaddedGrid(GridAxis::Horizontal, GridConstraint::Flexible, 2), {4, 2}, four_columns);
    CheckBoth(UnpaddedGrid(GridAxis::Horizontal, GridConstraint::FixedColumnCount, 3), {3, 3}, three_columns);
    CheckBoth(UnpaddedGrid(GridAxis::Horizontal, GridConstraint::FixedRowCount, 2), {4, 2}, four_columns);
}

TEST_CASE("ui grid: fixed row count is kept with a horizontal axis")
{
    const auto check = [](int32_t rows, GridShape shape, std::initializer_list<Vector2> expected) {
        CAPTURE(rows);
        CheckBoth(UnpaddedGrid(GridAxis::Horizontal, GridConstraint::FixedRowCount, rows), shape,
                  std::vector<Vector2>(expected));
    };
    check(3, {2, 3}, {{0, 0}, {50, 0}, {0, 35}, {0, 70}});
    check(4, {2, 4}, {{0, 0}, {50, 0}, {0, 35}, {0, 70}, {0, 105}});
    check(7, {2, 7}, {{0, 0}, {50, 0}, {0, 35}, {50, 35}, {0, 70}, {50, 70}, {0, 105}, {0, 140}, {0, 175}, {0, 210}});
    check(5, {1, 2}, {{0, 0}, {0, 35}});
}

TEST_CASE("ui grid: fixed column count is kept with a vertical axis")
{
    const std::array<Vector2, 4> expected = {{{0, 0}, {0, 35}, {50, 0}, {100, 0}}};
    CheckBoth(UnpaddedGrid(GridAxis::Vertical, GridConstraint::FixedColumnCount, 3), {3, 2}, expected);
}

TEST_CASE("ui grid: kept count follows the start corner")
{
    GridFixture fixture;
    GridLayoutGroup grid = UnpaddedGrid(GridAxis::Horizontal, GridConstraint::FixedRowCount, 3);
    grid.start_corner = GridCorner::LowerRight;
    const GridScene scene = MakeGrid(fixture, grid, 4);
    fixture.Update();
    const std::array<Vector2, 4> expected = {{{50, 70}, {0, 70}, {50, 35}, {50, 0}}};
    CheckCells(scene, expected);
}

TEST_CASE("ui grid: totals follow the constraint")
{
    struct Case
    {
        GridConstraint constraint;
        int32_t constraint_count;
        uint32_t child_count;
        float min_width;
        float preferred_width;
        float height;
    };
    const std::array<Case, 7> cases = {{
        {GridConstraint::Flexible, 2, 5, 70, 170, 135},
        {GridConstraint::FixedColumnCount, 2, 5, 120, 120, 170},
        {GridConstraint::FixedRowCount, 2, 5, 170, 170, 135},
        {GridConstraint::FixedRowCount, 3, 5, 120, 120, 170},
        {GridConstraint::Flexible, 2, 0, 70, 20, 70},
        {GridConstraint::FixedColumnCount, 2, 0, 120, 120, 65},
        {GridConstraint::FixedRowCount, 2, 0, 20, 20, 135},
    }};
    for (const Case& test : cases)
    {
        CAPTURE(static_cast<uint32_t>(test.constraint));
        CAPTURE(test.constraint_count);
        CAPTURE(test.child_count);
        GridLayoutGroup grid = DefaultGrid();
        grid.constraint = test.constraint;
        grid.constraint_count = test.constraint_count;
        CheckSizes(SumGridWidth(grid, test.child_count), test.min_width, test.preferred_width);
        CheckSizes(SumGridHeight(grid, test.child_count, PARENT_SIZE.x), test.height, test.height);
    }
}

TEST_CASE("ui grid: narrower than one cell")
{
    GridFixture fixture;
    const GridScene scene = MakeGrid(fixture, GridLayoutGroup{}, 3, {20.0f, 150.0f});
    fixture.Update();
    const std::array<Vector2, 3> expected = {{{0, 0}, {0, 100}, {0, 200}}};
    CheckCells(scene, expected, {100.0f, 100.0f});
}

TEST_CASE("ui grid: invalid values follow the rules")
{
    struct Expected
    {
        float min_width;
        float preferred_width;
        float height;
        GridShape shape;
        std::array<Vector2, 5> cells;
        Vector2 cell_size{40.0f, 30.0f};
    };
    const auto check = [](const GridLayoutGroup& grid, const Expected& expected) {
        CheckSizes(SumGridWidth(grid, 5), expected.min_width, expected.preferred_width);
        CheckSizes(SumGridHeight(grid, 5, PARENT_SIZE.x), expected.height, expected.height);
        CheckBoth(grid, expected.shape, expected.cells, expected.cell_size);
    };
    constexpr float NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN();
    const std::array<Vector2, 5> stacked = {{{10, 30}, {10, 30}, {10, 30}, {10, 30}, {10, 30}}};

    SUBCASE("horizontal pitch is zero")
    {
        GridLayoutGroup grid = DefaultGrid();
        grid.spacing.x = -40.0f;
        check(grid, {70, 70, 240, {5, 1}, stacked});
    }
    SUBCASE("horizontal pitch is negative")
    {
        GridLayoutGroup grid = DefaultGrid();
        grid.spacing.x = -50.0f;
        check(grid, {70, 50, 240, {5, 1}, {{{10, 30}, {0, 30}, {-10, 30}, {-20, 30}, {-30, 30}}}});
    }
    SUBCASE("vertical pitch is zero")
    {
        GridLayoutGroup grid = DefaultGrid();
        grid.spacing.y = -30.0f;
        grid.start_axis = GridAxis::Vertical;
        check(grid, {70, 170, 100, {1, 5}, stacked});
    }
    SUBCASE("constraint count is below two")
    {
        for (const int32_t count : {1, 0, -5})
        {
            CAPTURE(count);
            GridLayoutGroup grid = DefaultGrid();
            grid.constraint_count = count;
            grid.constraint = GridConstraint::FixedColumnCount;
            check(grid, {70, 70, 240, {1, 5}, {{{10, 30}, {10, 65}, {10, 100}, {10, 135}, {10, 170}}}});
            grid.constraint = GridConstraint::FixedRowCount;
            check(grid, {270, 270, 100, {5, 1}, {{{10, 30}, {60, 30}, {110, 30}, {160, 30}, {210, 30}}}});
        }
    }
    SUBCASE("spacing is not a number")
    {
        GridLayoutGroup grid = DefaultGrid();
        grid.spacing.x = NOT_A_NUMBER;
        check(grid, {70, 150, 135, {4, 2}, {{{10, 30}, {50, 30}, {90, 30}, {130, 30}, {10, 65}}}});
    }
    SUBCASE("cell size is not a number")
    {
        GridLayoutGroup grid = DefaultGrid();
        grid.cell_size.x = NOT_A_NUMBER;
        check(grid, {30, 50, 100, {5, 1}, {{{10, 30}, {20, 30}, {30, 30}, {40, 30}, {50, 30}}}, {0.0f, 30.0f}});
    }
    SUBCASE("horizontal pitch is tiny")
    {
        GridLayoutGroup grid = DefaultGrid();
        grid.cell_size.x = 1e-20f;
        grid.spacing.x = 0.0f;
        check(grid, {30, 30, 100, {5, 1}, stacked, {0.0f, 30.0f}});
    }
}

TEST_CASE("ui grid: no children")
{
    for (const GridConstraint constraint :
         {GridConstraint::Flexible, GridConstraint::FixedColumnCount, GridConstraint::FixedRowCount})
    {
        CAPTURE(static_cast<uint32_t>(constraint));
        GridLayoutGroup grid = DefaultGrid();
        grid.constraint = constraint;
        const GridCells cells = ComputeGridCells(grid, 0, PARENT_SIZE);
        CHECK(cells.columns == 1);
        CHECK(cells.rows == 1);
        CHECK(cells.per_main_axis == 1);
        CHECK(cells.child_count == 0);
        CHECK(cells.moved_count == 0);
        CHECK(cells.start.x == 0.0f);
        CHECK(cells.start.y == 0.0f);
    }
}

TEST_CASE("ui grid: negative total counts as zero")
{
    const GridLayoutGroup grid = UnpaddedGrid(GridAxis::Horizontal, GridConstraint::FixedColumnCount, 2);
    CHECK(IsNear(SumGridHeight(grid, 0, PARENT_SIZE.x).preferred, -5.0f));

    GridFixture fixture;
    const Entity parent = fixture.MakeRect(fixture.MakeCanvas(), PARENT_SIZE);
    VerticalLayoutGroup group;
    group.child_control_width = true;
    group.child_control_height = true;
    group.child_force_expand_width = false;
    group.child_force_expand_height = false;
    group.spacing = 5.0f;
    parent.Add(group);
    const Entity inner = fixture.MakeRect(parent, {70.0f, 20.0f});
    inner.Add(grid);
    const Entity next = fixture.MakeRect(parent, {70.0f, 20.0f});
    next.Add(LayoutElement{.preferred_height = 20.0f});
    fixture.Update();
    CHECK(IsNear(GetBox(inner, parent).height, 0.0f));
    CHECK(IsNear(GetBox(next, parent).top, 5.0f));
}

// 条件と期待値は、Unity で測った組と同じ。Min の幅は 3 + 4 + 40 = 47、Preferred の幅は 3 + 4 - 5 = 2。
TEST_CASE("ui grid: empty flexible grid fitted to the preferred width")
{
    GridLayoutGroup grid;
    grid.padding_left = 3;
    grid.padding_right = 4;
    grid.padding_top = 5;
    grid.padding_bottom = 6;
    grid.cell_size = {40.0f, 30.0f};
    grid.spacing = {5.0f, 7.0f};

    SUBCASE("without a layout element, the width rises to the min width")
    {
        GridFixture fixture;
        const GridScene scene = MakeGrid(fixture, grid, 0);
        scene.parent.Add(ContentSizeFitter{.horizontal_fit = ContentFitMode::PreferredSize});
        fixture.Update();
        CHECK(IsNear(scene.parent.Read<UiLayoutResult>().rect.size.x, 47.0f));
    }
    SUBCASE("a layout element with min width 0 lets the width fall below the grid's min width")
    {
        GridFixture fixture;
        const GridScene scene = MakeGrid(fixture, grid, 0);
        scene.parent.Add(LayoutElement{.min_width = 0.0f});
        scene.parent.Add(ContentSizeFitter{.horizontal_fit = ContentFitMode::PreferredSize});
        fixture.Update();
        CHECK(IsNear(scene.parent.Read<UiLayoutResult>().rect.size.x, 2.0f));
    }
}

TEST_CASE("ui grid: sits inside a vertical group")
{
    GridFixture fixture;
    const Entity parent = fixture.MakeRect(fixture.MakeCanvas(), {200.0f, 300.0f});
    VerticalLayoutGroup group;
    group.child_control_width = true;
    group.child_control_height = true;
    group.child_force_expand_height = false;
    group.spacing = 5.0f;
    parent.Add(group);
    const Entity inner = fixture.MakeRect(parent, {70.0f, 20.0f});
    inner.Add(DefaultGrid());
    const GridScene scene{inner, fixture.MakeCells(inner, 5)};
    const Entity next = fixture.MakeRect(parent, {70.0f, 20.0f});
    next.Add(LayoutElement{.preferred_height = 20.0f});
    fixture.Update();
    CHECK(IsNear(GetBox(inner, parent).width, 200.0f));
    CHECK(IsNear(GetBox(inner, parent).height, 135.0f));
    CHECK(IsNear(GetBox(next, parent).top, 140.0f));
    CheckCells(scene, UPPER_LEFT_CELLS);
}

TEST_CASE("ui grid: steady frame does not allocate")
{
    GridFixture fixture;
    const GridScene scene = MakeGrid(fixture, DefaultGrid());
    for (int frame = 0; frame < 3; ++frame)
    {
        fixture.Update();
    }
    const uint64_t layout_id = scene.cells[4].Read<UiLayoutResult>().layout_id;
    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    fixture.Update();
    CHECK(SDEngine::Tests::GetThreadAllocationCount() - before == 0);
    CHECK(scene.cells[4].Read<UiLayoutResult>().layout_id == layout_id);
    CheckCells(scene, UPPER_LEFT_CELLS);
}

TEST_CASE("ui components: grid layout group round trip")
{
    REQUIRE(SDEngine::Scene::ComponentRegistry::Get().Find("GridLayoutGroup").has_value());

    SDEngine::Scene::Scene scene;
    const SDEngine::Guid guid = TestGuid(1);
    Entity entity = *scene.CreateEntity(guid);
    entity.Add(EntityInfo{.name = "ui"});
    entity.Add(Transform{});
    entity.Add(RectTransform{});
    GridLayoutGroup grid;
    grid.enabled = false;
    grid.padding_left = 1;
    grid.padding_right = 2;
    grid.padding_top = 3;
    grid.padding_bottom = -4;
    grid.child_alignment = LayoutChildAlignment::LowerCenter;
    grid.cell_size = {12.5f, 34.0f};
    grid.spacing = {5.5f, -6.0f};
    grid.start_corner = GridCorner::LowerRight;
    grid.start_axis = GridAxis::Vertical;
    grid.constraint = GridConstraint::FixedRowCount;
    grid.constraint_count = 7;
    entity.Add(grid);

    const auto text = SDEngine::Scene::WriteSceneYaml(scene);
    REQUIRE(text.has_value());
    CAPTURE(*text);
    for (const char* name : {"GridLayoutGroup", "m_CellSize:", "m_Spacing:", "m_StartCorner:", "m_StartAxis:",
                             "m_Constraint:", "m_ConstraintCount:"})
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
    REQUIRE(loaded_entity->Has<GridLayoutGroup>());
    const GridLayoutGroup& actual = loaded_entity->Read<GridLayoutGroup>();
    CHECK(actual.enabled == grid.enabled);
    CHECK(actual.padding_left == grid.padding_left);
    CHECK(actual.padding_right == grid.padding_right);
    CHECK(actual.padding_top == grid.padding_top);
    CHECK(actual.padding_bottom == grid.padding_bottom);
    CHECK(actual.child_alignment == grid.child_alignment);
    CHECK(actual.cell_size.x == grid.cell_size.x);
    CHECK(actual.cell_size.y == grid.cell_size.y);
    CHECK(actual.spacing.x == grid.spacing.x);
    CHECK(actual.spacing.y == grid.spacing.y);
    CHECK(actual.start_corner == grid.start_corner);
    CHECK(actual.start_axis == grid.start_axis);
    CHECK(actual.constraint == grid.constraint);
    CHECK(actual.constraint_count == grid.constraint_count);
}
