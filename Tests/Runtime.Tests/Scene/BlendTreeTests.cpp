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
    using SDEngine::Asset::BlendTreeChildDesc;
    using SDEngine::Asset::BlendTreeDesc;
    using SDEngine::Scene::AnimatorParameterValue;
    using SDEngine::Scene::BlendTree;
    using SDEngine::Tests::TestGuid;

    constexpr double TOLERANCE = 0.001;
    constexpr float NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN();
    constexpr float INFINITE_VALUE = std::numeric_limits<float>::infinity();
    // 長さの並びに無い番号のクリップは、読めない。
    constexpr uint32_t UNREADABLE = 99;

    BlendTreeChildDesc Clip(uint32_t index, float threshold, float speed = 1.0f)
    {
        return {.motion = AssetRef{.guid = TestGuid(100 + index)}, .threshold = threshold, .speed = speed};
    }

    BlendTreeChildDesc Nested(int32_t tree, float threshold)
    {
        return {.blend_tree = tree, .threshold = threshold};
    }

    BlendTreeDesc Tree(std::vector<BlendTreeChildDesc> children, int32_t parameter = 0)
    {
        return {.parameter_x = parameter, .children = std::move(children)};
    }

    // lengths は、クリップの番号ごとの長さ。葉の motion は、クリップの番号になる。
    BlendTree Build(const std::vector<BlendTreeDesc>& trees, const std::vector<float>& lengths)
    {
        BlendTree tree;
        tree.Build(trees, 0, [&](const AssetRef& ref) -> std::optional<BlendTree::Clip> {
            for (uint32_t i = 0; i < lengths.size(); ++i)
            {
                if (ref.guid == TestGuid(100 + i))
                {
                    return BlendTree::Clip{.motion = i, .length = lengths[i]};
                }
            }
            return std::nullopt;
        });
        return tree;
    }

    void Evaluate(BlendTree& tree, float first, float second = 0.0f)
    {
        const std::array<AnimatorParameterValue, 2> parameters = {{{.float_value = first}, {.float_value = second}}};
        tree.Evaluate(parameters);
    }

    void CheckTree(const BlendTree& tree, const std::vector<double>& weights, double length)
    {
        const std::span<const BlendTree::Leaf> leaves = tree.GetLeaves();
        REQUIRE(leaves.size() == weights.size());
        for (size_t i = 0; i < weights.size(); ++i)
        {
            CAPTURE(i);
            CAPTURE(leaves[i].weight);
            CHECK(std::abs(leaves[i].weight - weights[i]) <= TOLERANCE);
        }
        CAPTURE(tree.GetCycleLength());
        CHECK(std::abs(tree.GetCycleLength() - length) <= TOLERANCE);
    }

    struct Expected
    {
        float value = 0.0f;
        std::vector<double> weights;
        double length = 0.0;
    };

    const std::vector<Expected>& Measured()
    {
        static const std::vector<Expected> EXPECTED = {{-1.0f, {1.0, 0.0, 0.0}, 1.0},
                                                       {0.25f, {0.75, 0.25, 0.0}, 1.25},
                                                       {0.5f, {0.5, 0.5, 0.0}, 1.5},
                                                       {2.0f, {0.0, 0.5, 0.5}, 3.0},
                                                       {9.0f, {0.0, 0.0, 1.0}, 4.0}};
        return EXPECTED;
    }
}

TEST_CASE("blend tree: 1d weights and length match unity")
{
    BlendTree tree = Build({Tree({Clip(0, 0.0f), Clip(1, 1.0f), Clip(2, 3.0f)})}, {1.0f, 2.0f, 4.0f});
    for (const Expected& expected : Measured())
    {
        CAPTURE(expected.value);
        Evaluate(tree, expected.value);
        CheckTree(tree, expected.weights, expected.length);
    }
}

TEST_CASE("blend tree: thresholds are sorted")
{
    BlendTree tree = Build({Tree({Clip(2, 3.0f), Clip(0, 0.0f), Clip(1, 1.0f)})}, {1.0f, 2.0f, 4.0f});
    REQUIRE(tree.GetLeaves().size() == 3);
    for (uint32_t i = 0; i < 3; ++i)
    {
        CHECK(tree.GetLeaves()[i].motion == i);
    }
    for (const Expected& expected : Measured())
    {
        CAPTURE(expected.value);
        Evaluate(tree, expected.value);
        CheckTree(tree, expected.weights, expected.length);
    }
}

TEST_CASE("blend tree: few children")
{
    BlendTree empty = Build({Tree({})}, {});
    BlendTree single = Build({Tree({Clip(0, 1.0f)})}, {3.0f});
    BlendTree pair = Build({Tree({Clip(0, 0.0f), Clip(1, 1.0f)})}, {1.0f, 2.0f});
    for (const float value : {-1.0f, 0.0f, 5.0f, NOT_A_NUMBER, INFINITE_VALUE, -INFINITE_VALUE})
    {
        CAPTURE(value);
        Evaluate(empty, value);
        CheckTree(empty, {}, 1.0);
        Evaluate(single, value);
        CheckTree(single, {1.0}, 3.0);
        // 数でない値は最初の子。
        Evaluate(pair, value);
        const bool is_last = value > 1.0f;
        CheckTree(pair, {is_last ? 0.0 : 1.0, is_last ? 1.0 : 0.0}, is_last ? 2.0 : 1.0);
    }
}

TEST_CASE("blend tree: equal thresholds")
{
    BlendTree tree =
        Build({Tree({Clip(0, 0.0f), Clip(1, 1.0f), Clip(2, 1.0f), Clip(3, 2.0f)})}, {1.0f, 2.0f, 4.0f, 3.0f});
    Evaluate(tree, 0.5f);
    CheckTree(tree, {0.5, 0.5, 0.0, 0.0}, 1.5);
    Evaluate(tree, 1.0f);
    CheckTree(tree, {0.0, 1.0, 1.0, 0.0}, 6.0);
    Evaluate(tree, 1.001f);
    CheckTree(tree, {0.0, 0.0, 0.999, 0.001}, 3.999);

    BlendTree same = Build({Tree({Clip(0, 1.0f), Clip(1, 1.0f)})}, {1.0f, 2.0f});
    for (const float value : {0.0f, 1.0f, 2.0f})
    {
        Evaluate(same, value);
        CheckTree(same, {1.0, 1.0}, 3.0);
    }
}

TEST_CASE("blend tree: nested weights multiply")
{
    BlendTree tree =
        Build({Tree({Clip(0, 0.0f), Nested(1, 1.0f)}), Tree({Clip(1, 0.0f), Clip(2, 1.0f)}, 1)}, {1.0f, 2.0f, 4.0f});
    Evaluate(tree, 0.5f, 0.5f);
    CheckTree(tree, {0.5, 0.25, 0.25}, 2.0);
    Evaluate(tree, 0.25f, 0.25f);
    CheckTree(tree, {0.75, 0.1875, 0.0625}, 1.375);

    // 葉の並びは、木が先でも子の順。
    BlendTree first =
        Build({Tree({Nested(1, 0.0f), Clip(0, 1.0f)}), Tree({Clip(1, 0.0f), Clip(2, 1.0f)}, 1)}, {1.0f, 2.0f, 4.0f});
    Evaluate(first, 0.25f, 0.25f);
    CheckTree(first, {0.5625, 0.1875, 0.25}, 2.125);
}

TEST_CASE("blend tree: child speed changes the length")
{
    for (const auto& [speed, length] :
         std::array<std::pair<float, double>, 4>{{{2.0f, 1.0}, {0.5f, 4.0}, {-1.0f, 2.0}, {0.01f, 200.0}}})
    {
        CAPTURE(speed);
        BlendTree tree = Build({Tree({Clip(0, 0.0f, speed)})}, {2.0f});
        Evaluate(tree, 0.0f);
        CheckTree(tree, {1.0}, length);
        CHECK(tree.GetLeaves()[0].speed == speed);
    }
}

TEST_CASE("blend tree: unusable children are removed")
{
    BlendTreeChildDesc middle{.threshold = 1.0f};
    SUBCASE("an empty motion")
    {
    }
    SUBCASE("an unreadable clip")
    {
        middle = Clip(UNREADABLE, 1.0f);
    }
    BlendTree tree = Build({Tree({Clip(0, 0.0f), middle, Clip(1, 2.0f)})}, {1.0f, 2.0f});
    Evaluate(tree, 0.5f);
    CheckTree(tree, {0.75, 0.25}, 1.25);
}

TEST_CASE("blend tree: an empty nested tree keeps its weight")
{
    BlendTree tree = Build({Tree({Clip(0, 0.0f), Nested(1, 1.0f)}), Tree({})}, {3.0f});
    Evaluate(tree, 0.5f);
    CheckTree(tree, {0.5}, 3.0);
    Evaluate(tree, 1.0f);
    CheckTree(tree, {0.0}, 1.0);
}

TEST_CASE("blend tree: a clip without a length counts as one second")
{
    BlendTree tree = Build({Tree({Clip(0, 0.0f), Clip(1, 1.0f)})}, {0.0f, NOT_A_NUMBER});
    Evaluate(tree, 0.5f);
    CheckTree(tree, {0.5, 0.5}, 1.0);
}

TEST_CASE("blend tree: evaluating does not allocate")
{
    BlendTree tree =
        Build({Tree({Clip(0, 0.0f), Nested(1, 1.0f)}), Tree({Clip(1, 0.0f), Clip(2, 1.0f)}, 1)}, {1.0f, 2.0f, 4.0f});
    REQUIRE(tree.GetLeaves().size() == 3);
    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    for (int32_t i = 0; i < 100; ++i)
    {
        Evaluate(tree, static_cast<float>(i) * 0.01f, static_cast<float>(100 - i) * 0.01f);
    }
    CHECK(SDEngine::Tests::GetThreadAllocationCount() == before);
}
