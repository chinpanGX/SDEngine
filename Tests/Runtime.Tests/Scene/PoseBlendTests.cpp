#include <array>
#include <cmath>
#include <initializer_list>
#include <numbers>
#include <utility>

#include <doctest/doctest.h>

#include "Scene/Animation/PoseBlend.h"

namespace
{
    using SDEngine::Float4;
    using SDEngine::Scene::ApplyAdditiveLayer;
    using SDEngine::Scene::ApplyOverrideLayer;
    using SDEngine::Scene::BlendPoses;
    using SDEngine::Scene::BonePose;
    using SDEngine::Scene::MakePoseDelta;
    using SDEngine::Scene::PoseChannels;

    double RotationDegrees(const Float4& q)
    {
        const double xyz = std::hypot(static_cast<double>(q.x), static_cast<double>(q.y), static_cast<double>(q.z));
        return 2.0 * std::atan2(xyz, std::abs(static_cast<double>(q.w))) * 180.0 / std::numbers::pi;
    }

    double Length(const Float4& q)
    {
        return std::sqrt(static_cast<double>(q.x) * q.x + static_cast<double>(q.y) * q.y +
                         static_cast<double>(q.z) * q.z + static_cast<double>(q.w) * q.w);
    }
}

TEST_CASE("pose blend: rotation matches the measured angles")
{
    const BonePose from{.position = {0.0f, 1.0f, 0.0f}};
    const float half = std::numbers::pi_v<float> / 3.0f; // 120 度の半分
    float sign = 1.0f;
    SUBCASE("符号が同じ")
    {
    }
    SUBCASE("符号が逆")
    {
        sign = -1.0f;
    }
    const BonePose to{.rotation = {0.0f, sign * std::sin(half), 0.0f, sign * std::cos(half)},
                      .position = {0.0f, 3.0f, 0.0f}};
    constexpr std::array<std::pair<float, double>, 5> EXPECTED = {
        {{0.0f, 0.0}, {0.25f, 27.796}, {0.5f, 60.0}, {0.75f, 92.204}, {1.0f, 120.0}}};
    for (const auto& [weight, degrees] : EXPECTED)
    {
        CAPTURE(weight);
        // 何も書かない実装を、初めの値で通さない。
        BonePose out{.rotation = {1.0f, 0.0f, 0.0f, 0.0f}, .position = {9.0f, 9.0f, 9.0f}};
        BlendPoses({&from, 1}, {&to, 1}, weight, {&out, 1});
        CHECK(std::abs(RotationDegrees(out.rotation) - degrees) <= 0.01);
        CHECK(Length(out.rotation) == doctest::Approx(1.0).epsilon(1e-5));
        CHECK(out.position.x == 0.0f);
        CHECK(out.position.y == doctest::Approx(1.0 + 2.0 * weight).epsilon(0.001));
    }
}

TEST_CASE("pose blend: opposite rotations stay finite")
{
    // 4 つの数の積の和が 0 で、真ん中の長さが 0 になる組。
    const BonePose from{.rotation = {0.5f, 0.5f, 0.5f, 0.5f}};
    const BonePose to{.rotation = {-0.5f, -0.5f, -0.5f, -0.5f}};
    const BonePose around_y{.rotation = {0.0f, 1.0f, 0.0f, 0.0f}};
    for (const BonePose* other : {&to, &around_y})
    {
        BonePose out{.rotation = {0.0f, 0.0f, 0.0f, 0.0f}};
        BlendPoses({&from, 1}, {other, 1}, 0.5f, {&out, 1});
        CHECK(std::isfinite(out.rotation.x));
        CHECK(std::isfinite(out.rotation.w));
        CHECK(Length(out.rotation) == doctest::Approx(1.0).epsilon(1e-5));
    }
}

TEST_CASE("pose blend: the output may be the same span as the input")
{
    std::array<BonePose, 2> poses = {BonePose{.position = {1.0f, 0.0f, 0.0f}},
                                     BonePose{.position = {3.0f, 0.0f, 0.0f}}};
    const std::array<BonePose, 2> to = {BonePose{.position = {2.0f, 0.0f, 0.0f}},
                                        BonePose{.position = {5.0f, 0.0f, 0.0f}}};
    BlendPoses(poses, to, 0.5f, poses);
    CHECK(poses[0].position.x == doctest::Approx(1.5));
    CHECK(poses[1].position.x == doctest::Approx(4.0));
    BlendPoses(poses, to, 0.0f, poses);
    CHECK(poses[1].position.x == doctest::Approx(4.0));
}

namespace
{
    BonePose PoseAt(double degrees, float y, float sign = 1.0f)
    {
        const double half = degrees * std::numbers::pi / 360.0;
        return {.rotation = {0.0f, sign * static_cast<float>(std::sin(half)), 0.0f,
                             sign * static_cast<float>(std::cos(half))},
                .position = {0.0f, y, 0.0f}};
    }

    BonePose SumPoses(const BonePose& rest, std::initializer_list<std::pair<BonePose, float>> poses, float weight_sum)
    {
        // 何も書かない実装と、初めの値を消さない実装を、通さない。
        BonePose sum{.rotation = {1.0f, 0.0f, 0.0f, 0.0f}, .position = {9.0f, 9.0f, 9.0f}};
        SDEngine::Scene::BeginPoseSum({&sum, 1});
        for (const auto& [pose, weight] : poses)
        {
            SDEngine::Scene::AddPose({&pose, 1}, weight, {&sum, 1});
        }
        SDEngine::Scene::FinishPoseSum({&rest, 1}, weight_sum, {&sum, 1});
        return sum;
    }
}

TEST_CASE("pose blend: a sum adds the positions")
{
    const BonePose rest = PoseAt(0.0, 5.0f);
    const BonePose one = PoseAt(0.0, 1.0f);
    const BonePose three = PoseAt(0.0, 3.0f);
    const auto check = [](const BonePose& sum, double y) {
        CAPTURE(sum.position.y);
        CHECK(std::abs(sum.position.x) <= 0.001f);
        CHECK(std::abs(sum.position.y - y) <= 0.001);
        CHECK(std::abs(sum.position.z) <= 0.001f);
    };
    check(SumPoses(rest, {{one, 0.5f}, {three, 0.5f}}, 1.0f), 2.0);
    check(SumPoses(rest, {{one, 1.0f}, {three, 1.0f}}, 2.0f), 4.0);
    check(SumPoses(rest, {{one, 0.75f}}, 0.75f), 2.0);
    check(SumPoses(rest, {}, 0.0f), 5.0);
}

TEST_CASE("pose blend: a sum normalizes the rotation")
{
    for (const float sign : {1.0f, -1.0f})
    {
        CAPTURE(sign);
        const BonePose sum = SumPoses(BonePose{}, {{PoseAt(0.0, 0.0f), 1.0f}, {PoseAt(90.0, 0.0f, sign), 1.0f}}, 2.0f);
        CHECK(std::abs(RotationDegrees(sum.rotation) - 45.0) <= 0.01);
        CHECK(std::abs(Length(sum.rotation) - 1.0) <= 1e-5);
    }
}

TEST_CASE("pose blend: an empty sum uses the rest rotation")
{
    for (const float weight_sum : {0.0f, 1.0f})
    {
        CAPTURE(weight_sum);
        const BonePose sum = SumPoses(PoseAt(30.0, 0.0f), {}, weight_sum);
        CHECK(std::isfinite(Length(sum.rotation)));
        CHECK(std::abs(RotationDegrees(sum.rotation) - 30.0) <= 0.01);
    }
}

TEST_CASE("pose blend: additive matches unity")
{
    struct Row
    {
        float weight;
        float time;
        Float4 expected;
    };
    // Unity の Generic で測った値。クリップの回転は、2 つのキーの成分を線形に混ぜて、長さを 1 にしたもの。
    constexpr std::array<Row, 6> ROWS = {{{0.5f, 0.25f, {0.04325f, 0.41847f, -0.13425f, 0.89721f}},
                                          {0.5f, 0.5f, {0.06768f, 0.49254f, -0.06678f, 0.86508f}},
                                          {0.5f, 0.75f, {0.09428f, 0.56915f, 0.01021f, 0.81675f}},
                                          {0.3f, 0.5f, {0.04968f, 0.43828f, -0.11679f, 0.88983f}},
                                          {1.0f, 0.5f, {0.10796f, 0.60672f, 0.05140f, 0.78587f}},
                                          {1.0f, 0.75f, {0.14725f, 0.70631f, 0.17713f, 0.66938f}}}};
    const BonePose lower{.rotation = {0.02149f, 0.34976f, -0.19191f, 0.91672f}, .position = {10.0f, 20.0f, 30.0f}};
    const BonePose first{.rotation = {0.16639f, -0.13593f, 0.06523f, 0.97446f}, .position = {5.0f, 5.0f, 5.0f}};
    const BonePose last{.rotation = {-0.06854f, 0.37497f, 0.52801f, 0.75889f}, .position = {6.0f, 7.0f, 8.0f}};
    const PoseChannels all = PoseChannels::All;
    for (const Row& row : ROWS)
    {
        CAPTURE(row.weight);
        CAPTURE(row.time);
        BonePose pose;
        BlendPoses({&first, 1}, {&last, 1}, row.time, {&pose, 1});
        MakePoseDelta({&first, 1}, {&pose, 1}, {&pose, 1});
        BonePose out = lower;
        ApplyAdditiveLayer({&pose, 1}, {&all, 1}, row.weight, {&out, 1});
        BonePose difference;
        const BonePose expected{.rotation = row.expected};
        MakePoseDelta({&expected, 1}, {&out, 1}, {&difference, 1});
        CHECK(RotationDegrees(difference.rotation) <= 0.01);
        const float amount = row.weight * row.time;
        CHECK(std::abs(out.position.x - (10.0f + amount)) <= 0.001f);
        CHECK(std::abs(out.position.y - (20.0f + 2.0f * amount)) <= 0.001f);
        CHECK(std::abs(out.position.z - (30.0f + 3.0f * amount)) <= 0.001f);
    }

    const float half = std::numbers::pi_v<float> / 3.0f; // 120 度の半分
    const BonePose turn{.rotation = {std::sin(half), 0.0f, 0.0f, std::cos(half)}};
    for (const auto& [weight, degrees] :
         std::array<std::pair<float, double>, 3>{{{0.25f, 46.826}, {0.5f, 81.787}, {2.0f, 147.796}}})
    {
        CAPTURE(weight);
        BonePose out;
        ApplyAdditiveLayer({&turn, 1}, {&all, 1}, weight, {&out, 1});
        CHECK(std::abs(RotationDegrees(out.rotation) - degrees) <= 0.01);
    }
}

TEST_CASE("pose blend: additive uses the short way")
{
    const float half = std::numbers::pi_v<float> / 3.0f;
    const BonePose turn{.rotation = {std::sin(half), 0.0f, 0.0f, std::cos(half)}};
    const BonePose flipped{.rotation = {-turn.rotation.x, 0.0f, 0.0f, -turn.rotation.w}};
    const PoseChannels all = PoseChannels::All;
    BonePose expected;
    BonePose actual;
    ApplyAdditiveLayer({&turn, 1}, {&all, 1}, 0.5f, {&expected, 1});
    ApplyAdditiveLayer({&flipped, 1}, {&all, 1}, 0.5f, {&actual, 1});
    CHECK(actual.rotation.x == expected.rotation.x);
    CHECK(actual.rotation.w == expected.rotation.w);
}

TEST_CASE("pose blend: layers keep the components without a value")
{
    const BonePose pose{.rotation = {1.0f, 0.0f, 0.0f, 0.0f}, .position = {1.0f, 1.0f, 1.0f}};
    for (const auto apply : {&ApplyOverrideLayer, &ApplyAdditiveLayer})
    {
        for (const PoseChannels channels : {PoseChannels::None, PoseChannels::Rotation, PoseChannels::Position})
        {
            BonePose out;
            apply({&pose, 1}, {&channels, 1}, 1.0f, {&out, 1});
            CHECK(out.rotation.x == (channels == PoseChannels::Rotation ? 1.0f : 0.0f));
            CHECK(out.position.x == (channels == PoseChannels::Position ? 1.0f : 0.0f));
        }
    }
}
