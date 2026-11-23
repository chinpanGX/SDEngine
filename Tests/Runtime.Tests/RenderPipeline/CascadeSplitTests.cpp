#include <algorithm>
#include <cmath>
#include <cstdint>

#include <doctest/doctest.h>

#include "RenderPipeline/Shadows/CascadedShadowMap.h"

// CSM（FR-RND-04、D-RND-05）の分割の範囲と、正射影のテクセルスナップの CPU のテスト。

TEST_CASE("cascade splits blend logarithmic and uniform splits half and half")
{
    using namespace SDEngine::RenderPipeline;
    const auto splits =
        ComputeCascadeSplits({.near_plane = 0.3f, .max_distance = 150.0f, .cascade_count = 4, .lambda = 0.5f});
    CHECK(splits[0] == doctest::Approx(0.3f));
    for (uint32_t index = 1; index <= 3; ++index)
    {
        const float ratio = static_cast<float>(index) / 4.0f;
        const float logarithmic = 0.3f * std::pow(150.0f / 0.3f, ratio);
        const float uniform = 0.3f + (150.0f - 0.3f) * ratio;
        CHECK(splits[index] == doctest::Approx(0.5f * logarithmic + 0.5f * uniform));
    }
    CHECK(splits[4] == doctest::Approx(150.0f));
}

TEST_CASE("cascade splits increase and stay within the max distance")
{
    using namespace SDEngine::RenderPipeline;
    const auto splits =
        ComputeCascadeSplits({.near_plane = 0.1f, .max_distance = 60.0f, .cascade_count = 3, .lambda = 0.5f});
    CHECK(splits[3] == doctest::Approx(60.0f));
    CHECK(splits[4] == doctest::Approx(60.0f));
    for (uint32_t index = 0; index < 3; ++index)
    {
        CHECK(splits[index] < splits[index + 1]);
    }
}

namespace
{
    SDEngine::RenderPipeline::CascadeProjectionDesc MakeDesc(float camera_x, float camera_z)
    {
        SDEngine::RenderPipeline::CascadeProjectionDesc desc;
        desc.camera_position = {camera_x, 2.0f, camera_z};
        desc.camera_rotation = SDEngine::MakeLookRotation({0.3f, -0.2f, 1.0f}, {0, 1, 0});
        desc.slice_near = 0.3f;
        desc.slice_far = 12.0f;
        desc.to_light = {0.4f, 0.8f, -0.45f};
        desc.resolution = 2048;
        return desc;
    }

    void CheckOnGrid(const SDEngine::RenderPipeline::CascadeProjection& projection)
    {
        const float x = projection.snapped_origin.x / projection.texel_size;
        const float y = projection.snapped_origin.y / projection.texel_size;
        CHECK(std::abs(x - std::round(x)) < 1e-4f);
        CHECK(std::abs(y - std::round(y)) < 1e-4f);
    }
}

TEST_CASE("cascade projection origin stays on the texel grid while the camera moves less than one texel")
{
    using namespace SDEngine::RenderPipeline;
    const CascadeProjection first = ComputeCascadeProjection(MakeDesc(0.0f, 0.0f));
    CHECK(first.texel_size > 0.0f);
    CHECK(first.radius > 0.0f);
    CheckOnGrid(first);

    // カメラを 1/8 テクセルずつ 16 回（合わせて 2 テクセル）動かす。原点は、どの時点でも格子に乗り、動くときは
    // 1 テクセルの整数倍だけ動く。
    CascadeProjection previous = first;
    uint32_t changes = 0;
    for (int step = 1; step <= 16; ++step)
    {
        const float move = static_cast<float>(step) * first.texel_size / 8.0f;
        const CascadeProjection current = ComputeCascadeProjection(MakeDesc(move, 0.0f));
        CheckOnGrid(current);
        // テクセルの大きさは、動いても変わらない（球で囲むため）。
        CHECK(current.texel_size == doctest::Approx(first.texel_size));
        const float dx = (current.snapped_origin.x - previous.snapped_origin.x) / first.texel_size;
        const float dy = (current.snapped_origin.y - previous.snapped_origin.y) / first.texel_size;
        CHECK(std::abs(dx - std::round(dx)) < 1e-3f);
        CHECK(std::abs(dy - std::round(dy)) < 1e-3f);
        if (std::abs(dx) > 0.5f || std::abs(dy) > 0.5f)
        {
            ++changes;
        }
        previous = current;
    }
    // カメラの移動の合計は 2 テクセル未満の方向に高々 2 テクセルなので、原点が動く回数は多くない。
    CHECK(changes <= 4);
}

TEST_CASE("cascade projection origin does not change for a tiny camera move")
{
    using namespace SDEngine::RenderPipeline;
    const CascadeProjection base = ComputeCascadeProjection(MakeDesc(0.0f, 0.0f));
    // 動かす量がテクセルの 1000 分の 1 なら、格子の境目をまたがない限り原点は同じ（開始位置を 8 通り試す）。
    uint32_t unchanged = 0;
    for (int start = 0; start < 8; ++start)
    {
        const float offset = static_cast<float>(start) * base.texel_size / 8.0f;
        const CascadeProjection a = ComputeCascadeProjection(MakeDesc(offset, 0.0f));
        const CascadeProjection b = ComputeCascadeProjection(MakeDesc(offset + base.texel_size * 0.001f, 0.0f));
        if (a.snapped_origin == b.snapped_origin)
        {
            ++unchanged;
        }
    }
    CHECK(unchanged >= 7);
}

TEST_CASE("cascade projection maps the camera position into the light clip volume with a Reverse-Z depth")
{
    using namespace SDEngine::RenderPipeline;
    const CascadeProjectionDesc desc = MakeDesc(0.0f, 0.0f);
    const CascadeProjection projection = ComputeCascadeProjection(desc);
    const SDEngine::Float3 clip = SDEngine::TransformPoint(desc.camera_position, projection.view_projection);
    CHECK(clip.x >= -1.0f);
    CHECK(clip.x <= 1.0f);
    CHECK(clip.y >= -1.0f);
    CHECK(clip.y <= 1.0f);
    CHECK(clip.z > 0.0f);
    CHECK(clip.z < 1.0f);
}
