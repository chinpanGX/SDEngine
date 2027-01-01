#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "Common/AllocationCounter.h"
#include "Common/TestGuid.h"
#include "Scene/Animation/BlendTree.h"

namespace
{
    using SDEngine::AssetRef;
    using SDEngine::Float2;
    using SDEngine::Asset::BlendTreeChildDesc;
    using SDEngine::Asset::BlendTreeDesc;
    using SDEngine::Asset::BlendTreeType;
    using SDEngine::Scene::AnimatorParameterValue;
    using SDEngine::Scene::BlendTree;
    using SDEngine::Tests::TestGuid;
    using Points = std::vector<Float2>;
    using Weights = std::vector<double>;

    constexpr double TOLERANCE = 0.001;
    constexpr float NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN();
    constexpr float INFINITE_VALUE = std::numeric_limits<float>::infinity();
    constexpr BlendTreeType SIMPLE = BlendTreeType::SimpleDirectional2D;
    constexpr BlendTreeType DIRECTIONAL = BlendTreeType::FreeformDirectional2D;
    constexpr BlendTreeType CARTESIAN = BlendTreeType::FreeformCartesian2D;
    constexpr std::array<BlendTreeType, 3> TYPES = {SIMPLE, DIRECTIONAL, CARTESIAN};
    // 読めないクリップの番号。
    constexpr uint32_t UNREADABLE = 99;

    const Points FIVE = {{0.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 0.0f}, {0.0f, -1.0f}, {-1.0f, 0.0f}};
    const Points SEVEN = {{0.0f, 0.0f},   {0.3f, 1.1f},  {1.4f, 0.2f}, {0.5f, -1.2f},
                          {-0.9f, -0.4f}, {-1.1f, 0.8f}, {1.0f, 1.0f}};
    const Points THREE = {{0.0f, 1.0f}, {1.0f, -1.0f}, {-1.0f, -1.0f}};
    const Points CENTER_AND_THREE = {{0.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, -1.0f}, {-1.0f, -1.0f}};
    const Points LINE = {{-1.0f, 0.0f}, {0.0f, 0.0f}, {1.0f, 0.0f}};
    const Points SLANTED_LINE = {{1.0f, 0.0f}, {2.0f, 1.0f}, {3.0f, 2.0f}};

    // 同じ位置の子が無い並び。
    const std::vector<Points>& DistinctLists()
    {
        static const std::vector<Points> LISTS = {{{0.0f, 0.0f}},
                                                  {{1.0f, 0.0f}},
                                                  {{0.0f, 0.0f}, {1.0f, 0.0f}},
                                                  {{0.0f, 1.0f}, {1.0f, 0.0f}},
                                                  {{-1.0f, 0.0f}, {1.0f, 0.0f}},
                                                  FIVE,
                                                  SEVEN,
                                                  THREE,
                                                  CENTER_AND_THREE,
                                                  LINE,
                                                  SLANTED_LINE};
        return LISTS;
    }

    const std::vector<Points>& EqualLists()
    {
        static const std::vector<Points> LISTS = {{{1.0f, 0.0f}, {1.0f, 0.0f}},
                                                  {{0.0f, 0.0f}, {0.0f, 1.0f}, {0.0f, 1.0f}},
                                                  {{0.0f, 0.0f}, {0.0f, 0.0f}, {1.0f, 0.0f}, {0.0f, 1.0f}}};
        return LISTS;
    }

    std::vector<float> Compute(BlendTreeType type, const Points& positions, const Float2& value)
    {
        // 前の値が残る実装を通さない。
        std::vector<float> weights(positions.size(), 9.0f);
        SDEngine::Scene::ComputeBlendTreeWeights({.type = type, .positions = positions, .value = value}, weights);
        return weights;
    }

    void CheckWeights(BlendTreeType type, const Points& positions, const Float2& value, const Weights& expected)
    {
        CAPTURE(static_cast<int32_t>(type));
        CAPTURE(value.x);
        CAPTURE(value.y);
        const std::vector<float> weights = Compute(type, positions, value);
        REQUIRE(weights.size() == expected.size());
        for (size_t i = 0; i < weights.size(); ++i)
        {
            CAPTURE(i);
            CAPTURE(weights[i]);
            CHECK(std::abs(weights[i] - expected[i]) <= TOLERANCE);
        }
    }

    void CheckSumIsOne(BlendTreeType type, const Points& positions, const Float2& value)
    {
        double sum = 0.0;
        bool is_valid = true;
        for (const float weight : Compute(type, positions, value))
        {
            is_valid = is_valid && std::isfinite(weight) && weight >= -1e-6f;
            sum += weight;
        }
        CAPTURE(static_cast<int32_t>(type));
        CAPTURE(positions.size());
        CAPTURE(value.x);
        CAPTURE(value.y);
        CHECK(is_valid);
        CHECK(std::abs(sum - 1.0) <= TOLERANCE);
    }

    BlendTreeChildDesc Clip(uint32_t index, const Float2& position, float threshold = 0.0f)
    {
        return {.motion = AssetRef{.guid = TestGuid(100 + index)}, .threshold = threshold, .position = position};
    }

    BlendTreeChildDesc Nested(int32_t tree, const Float2& position, float threshold = 0.0f)
    {
        return {.blend_tree = tree, .threshold = threshold, .position = position};
    }

    BlendTreeDesc OuterTree(BlendTreeType type, std::vector<BlendTreeChildDesc> children)
    {
        return {.type = type, .parameter_x = 0, .parameter_y = 1, .children = std::move(children)};
    }

    // 単独の重みは 0.32、0.2、0.48。
    BlendTreeDesc InnerTree()
    {
        return {.type = CARTESIAN,
                .parameter_x = 2,
                .parameter_y = 3,
                .children = {Clip(1, {0.0f, 0.0f}), Clip(2, {2.0f, 0.0f}), Clip(3, {0.0f, 2.0f})}};
    }

    void CheckLeaves(const std::vector<BlendTreeDesc>& trees, const Weights& expected)
    {
        constexpr std::array<AnimatorParameterValue, 5> PARAMETERS = {{{.float_value = 0.25f},
                                                                       {.float_value = 0.5f},
                                                                       {.float_value = 0.5f},
                                                                       {.float_value = 1.2f},
                                                                       {.float_value = 0.25f}}};
        BlendTree tree;
        tree.Build(trees, 0, [](const AssetRef& ref) -> std::optional<BlendTree::Clip> {
            return ref.guid == TestGuid(100 + UNREADABLE) ? std::nullopt
                                                          : std::optional(BlendTree::Clip{.length = 1.0f});
        });
        tree.Evaluate(PARAMETERS);
        const std::span<const BlendTree::Leaf> leaves = tree.GetLeaves();
        REQUIRE(leaves.size() == expected.size());
        for (size_t i = 0; i < expected.size(); ++i)
        {
            CAPTURE(i);
            CAPTURE(leaves[i].weight);
            CHECK(std::abs(leaves[i].weight - expected[i]) <= TOLERANCE);
        }
    }
}

TEST_CASE("blend tree 2d: the five points match unity")
{
    CheckWeights(SIMPLE, FIVE, {0.0f, 0.5f}, {0.5, 0.5, 0.0, 0.0, 0.0});
    CheckWeights(SIMPLE, FIVE, {0.5f, 0.5f}, {0.0, 0.5, 0.5, 0.0, 0.0});
    CheckWeights(SIMPLE, FIVE, {0.25f, 0.5f}, {0.25, 0.5, 0.25, 0.0, 0.0});
    CheckWeights(SIMPLE, FIVE, {-0.3f, 0.1f}, {0.6, 0.1, 0.0, 0.0, 0.3});
    CheckWeights(SIMPLE, FIVE, {2.0f, 0.0f}, {0.0, 0.0, 1.0, 0.0, 0.0});

    CheckWeights(DIRECTIONAL, FIVE, {0.0f, 0.5f}, {0.5, 0.5, 0.0, 0.0, 0.0});
    CheckWeights(DIRECTIONAL, FIVE, {0.5f, 0.5f}, {0.279, 0.360, 0.360, 0.0, 0.0});
    CheckWeights(DIRECTIONAL, FIVE, {0.25f, 0.5f}, {0.362, 0.410, 0.228, 0.0, 0.0});
    CheckWeights(DIRECTIONAL, FIVE, {-0.3f, 0.1f}, {0.574, 0.170, 0.0, 0.0, 0.256});
    CheckWeights(DIRECTIONAL, FIVE, {2.0f, 0.0f}, {0.0, 0.0, 1.0, 0.0, 0.0});

    CheckWeights(CARTESIAN, FIVE, {0.0f, 0.5f}, {0.5, 0.5, 0.0, 0.0, 0.0});
    CheckWeights(CARTESIAN, FIVE, {0.5f, 0.5f}, {0.333, 0.333, 0.333, 0.0, 0.0});
    CheckWeights(CARTESIAN, FIVE, {0.25f, 0.5f}, {0.4, 0.4, 0.2, 0.0, 0.0});
    CheckWeights(CARTESIAN, FIVE, {-0.3f, 0.1f}, {0.636, 0.091, 0.0, 0.0, 0.273});
    CheckWeights(CARTESIAN, FIVE, {2.0f, 0.0f}, {0.0, 0.0, 1.0, 0.0, 0.0});
}

TEST_CASE("blend tree 2d: uneven children match unity")
{
    CheckWeights(SIMPLE, SEVEN, {-0.3f, 0.1f}, {0.70690, 0.0, 0.0, 0.0, 0.11207, 0.18103, 0.0});
    CheckWeights(SIMPLE, THREE, {0.0f, 0.5f}, {0.66667, 0.16667, 0.16667});
    CheckWeights(SIMPLE, THREE, {3.0f, 1.0f}, {0.57143, 0.42857, 0.0});

    CheckWeights(DIRECTIONAL, SEVEN, {-0.3f, 0.1f}, {0.58476, 0.0, 0.0, 0.0, 0.23014, 0.18510, 0.0});
    CheckWeights(DIRECTIONAL, SEVEN, {0.25f, 0.5f}, {0.50666, 0.47822, 0.0, 0.0, 0.0, 0.0, 0.01512});
    CheckWeights(DIRECTIONAL, SEVEN, {0.5f, 0.5f}, {0.32343, 0.29060, 0.0, 0.0, 0.0, 0.0, 0.38597});
    CheckWeights(DIRECTIONAL, CENTER_AND_THREE, {0.5f, 0.0f}, {0.52878, 0.23673, 0.23449, 0.0});
    CheckWeights(DIRECTIONAL, CENTER_AND_THREE, {2.0f, 0.0f}, {0.0, 0.29704, 0.70296, 0.0});
    CheckWeights(DIRECTIONAL, THREE, {0.5f, 0.5f}, {0.68828, 0.31172, 0.0});
    CheckWeights(DIRECTIONAL, THREE, {0.0f, 0.0f}, {1.0, 0.0, 0.0});
    CheckWeights(DIRECTIONAL, {{0.0f, 0.0f}, {1.0f, 0.0f}}, {0.0f, 0.5f}, {0.69076, 0.30924});

    CheckWeights(CARTESIAN, SEVEN, {-0.3f, 0.1f}, {0.61672, 0.01244, 0.0, 0.0, 0.19168, 0.17916, 0.0});
    CheckWeights(CARTESIAN, SEVEN, {0.982776f, -0.7277312f}, {0.16143, 0.0, 0.33170, 0.50687, 0.0, 0.0, 0.0});
}

TEST_CASE("blend tree 2d: the weights always sum to one")
{
    std::vector<Float2> values;
    for (int32_t y = -10; y <= 10; ++y)
    {
        for (int32_t x = -10; x <= 10; ++x)
        {
            values.push_back({static_cast<float>(x) * 0.25f, static_cast<float>(y) * 0.25f});
        }
    }
    constexpr std::array<float, 4> SPECIAL = {NOT_A_NUMBER, INFINITE_VALUE, -INFINITE_VALUE, 0.5f};
    for (const float y : SPECIAL)
    {
        for (const float x : SPECIAL)
        {
            values.push_back({x, y});
        }
    }
    for (const std::vector<Points>* lists : {&DistinctLists(), &EqualLists()})
    {
        for (const Points& positions : *lists)
        {
            for (const Float2& value : values)
            {
                for (const BlendTreeType type : TYPES)
                {
                    CheckSumIsOne(type, positions, value);
                }
            }
        }
    }
}

TEST_CASE("blend tree 2d: values that are not finite")
{
    const Weights center = {1.0, 0.0, 0.0, 0.0, 0.0};
    const Weights equal = {0.2, 0.2, 0.2, 0.2, 0.2};
    const Float2 not_a_number = {NOT_A_NUMBER, 0.5f};
    const Float2 right = {INFINITE_VALUE, 0.0f};
    const Float2 down = {0.0f, -INFINITE_VALUE};
    CheckWeights(SIMPLE, FIVE, not_a_number, center);
    CheckWeights(SIMPLE, FIVE, right, center);
    CheckWeights(SIMPLE, FIVE, down, center);
    CheckWeights(DIRECTIONAL, FIVE, not_a_number, center);
    CheckWeights(DIRECTIONAL, FIVE, right, equal);
    CheckWeights(DIRECTIONAL, FIVE, down, equal);
    CheckWeights(CARTESIAN, FIVE, not_a_number, equal);
    CheckWeights(CARTESIAN, FIVE, right, {0.0, 0.0, 1.0, 0.0, 0.0});
    CheckWeights(CARTESIAN, FIVE, down, {0.0, 0.0, 0.0, 1.0, 0.0});
}

TEST_CASE("blend tree 2d: a child position gives one")
{
    for (const Points& positions : DistinctLists())
    {
        for (size_t i = 0; i < positions.size(); ++i)
        {
            Weights expected(positions.size(), 0.0);
            expected[i] = 1.0;
            for (const BlendTreeType type : TYPES)
            {
                CheckWeights(type, positions, positions[i], expected);
            }
        }
    }
}

TEST_CASE("blend tree 2d: equal positions")
{
    const Points top = {{0.0f, 0.0f}, {0.0f, 1.0f}, {0.0f, 1.0f}};
    CheckWeights(SIMPLE, top, {0.0f, 1.0f}, {0.0, 1.0, 0.0});
    CheckWeights(DIRECTIONAL, top, {0.0f, 1.0f}, {0.0, 0.5, 0.5});
    CheckWeights(CARTESIAN, top, {0.0f, 1.0f}, {0.0, 0.5, 0.5});
    CheckWeights(SIMPLE, {{0.0f, 0.0f}, {0.0f, 0.0f}, {1.0f, 0.0f}, {0.0f, 1.0f}}, {0.25f, 0.5f},
                 {0.25, 0.0, 0.25, 0.5});
}

TEST_CASE("blend tree 2d: a value on a child direction")
{
    const Points positions = {{0.0f, 1.0f}, {1.0f, 0.0f}};
    CheckWeights(SIMPLE, positions, {0.0f, 0.5f}, {0.75, 0.25});
    CheckWeights(SIMPLE, positions, {0.5f, 0.0f}, {0.5, 0.5});
}

TEST_CASE("blend tree 2d: children on a line")
{
    CheckWeights(SIMPLE, LINE, {0.0f, 0.5f}, {0.0, 1.0, 0.0});
    CheckWeights(SIMPLE, LINE, {0.5f, 0.0f}, {0.0, 1.0, 0.0});
    for (const BlendTreeType type : TYPES)
    {
        CheckSumIsOne(type, SLANTED_LINE, {-2.0f, 5.0f});
    }
}

TEST_CASE("blend tree 2d: no child and one child")
{
    constexpr std::array<Float2, 5> VALUES = {
        {{0.0f, 0.0f}, {1.0f, 0.0f}, {-3.0f, 2.0f}, {NOT_A_NUMBER, 0.0f}, {0.0f, INFINITE_VALUE}}};
    for (const BlendTreeType type : TYPES)
    {
        for (const Float2& value : VALUES)
        {
            CheckWeights(type, {}, value, {});
            CheckWeights(type, {{0.5f, -1.0f}}, value, {1.0});
        }
    }
}

TEST_CASE("blend tree 2d: computing does not allocate")
{
    std::array<float, 7> weights{};
    REQUIRE(SEVEN.size() == weights.size());
    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    for (int32_t i = 0; i < 100; ++i)
    {
        for (const BlendTreeType type : TYPES)
        {
            const float x = static_cast<float>(i) * 0.02f - 1.0f;
            SDEngine::Scene::ComputeBlendTreeWeights({.type = type, .positions = SEVEN, .value = {x, 0.5f}}, weights);
        }
    }
    CHECK(SDEngine::Tests::GetThreadAllocationCount() == before);
}

TEST_CASE("blend tree 2d: nested trees use their own positions and parameters")
{
    CheckLeaves(
        {OuterTree(SIMPLE, {Clip(0, {0.0f, 0.0f}), Nested(1, {0.0f, 1.0f}), Clip(4, {1.0f, 0.0f})}), InnerTree()},
        {0.25, 0.16, 0.1, 0.24, 0.25});

    const BlendTreeDesc line = {.parameter_x = 4, .children = {Clip(0, {}, 0.0f), Nested(1, {}, 1.0f)}};
    CheckLeaves({line, InnerTree()}, {0.75, 0.08, 0.05, 0.12});
}

TEST_CASE("blend tree 2d: a child without a motion is removed with its position")
{
    const BlendTreeChildDesc empty = {.position = {1.0f, 1.0f}};
    const auto check = [](BlendTreeType type, const Weights& expected) {
        for (const BlendTreeChildDesc& removed :
             {BlendTreeChildDesc{.position = {1.0f, 1.0f}}, Clip(UNREADABLE, {1.0f, 1.0f})})
        {
            CheckLeaves(
                {OuterTree(type, {Clip(0, {0.0f, 0.0f}), removed, Clip(1, {0.0f, 1.0f}), Clip(2, {1.0f, 0.0f})})},
                expected);
        }
        CheckLeaves({OuterTree(type, {Clip(0, {0.0f, 0.0f}), Clip(1, {0.0f, 1.0f}), Clip(2, {1.0f, 0.0f})})}, expected);
    };
    check(SIMPLE, {0.25, 0.5, 0.25});
    check(DIRECTIONAL, {0.362, 0.410, 0.228});
    check(CARTESIAN, {0.4, 0.4, 0.2});

    CheckLeaves({OuterTree(SIMPLE, {Clip(0, {0.0f, 0.0f}), empty, Nested(1, {0.0f, 1.0f}), Clip(4, {1.0f, 0.0f})}),
                 InnerTree()},
                {0.25, 0.16, 0.1, 0.24, 0.25});
}
