#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <ostream>
#include <span>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "Common/AllocationCounter.h"
#include "RenderPipeline/Volume/VolumeInput.h"
#include "RenderPipeline/Volume/VolumeManager.h"
#include "RenderPipeline/Volume/VolumeProfile.h"
#include "RenderPipeline/Volume/VolumeStack.h"
#include "RenderPipeline/VolumeTestComponents.h"

// 期待値は Volume のブレンドの式を手で計算した値（test_volume_blend と同じ考え方の配置を CPU で組む）。許容値は
// 1e-5。
namespace
{
    using namespace SDEngine;
    using namespace SDEngine::RenderPipeline;

    constexpr double TOLERANCE = 1e-5;
    constexpr Vector3 ORIGIN{0.0f, 0.0f, 0.0f};

    // float_value だけを持つ Profile。overridden が false なら、値があっても override しない。
    VolumeProfile MakeFloatProfile(float value, bool overridden = true)
    {
        VolumeProfile profile;
        TestVolumeAll& component = profile.Add<TestVolumeAll>();
        component.float_value.value = value;
        component.float_value.override_state = overridden;
        return profile;
    }

    VolumeInput Global(const VolumeProfile& profile, float weight = 1.0f, float priority = 0.0f, uint32_t order = 0)
    {
        VolumeInput input;
        input.mode = VolumeMode::Global;
        input.profile = &profile;
        input.weight = weight;
        input.priority = priority;
        input.registration_order = order;
        return input;
    }

    DirectX::XMFLOAT4X4 Translation(float x, float y, float z)
    {
        DirectX::XMFLOAT4X4 matrix{1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f,
                                   0.0f, 0.0f, 1.0f, 0.0f, x,    y,    z,    1.0f};
        return matrix;
    }

    VolumeInput LocalSphere(const VolumeProfile& profile, float radius, float blend_distance)
    {
        VolumeInput input;
        input.mode = VolumeMode::Local;
        input.shape = VolumeShape::Sphere;
        input.radius = radius;
        input.blend_distance = blend_distance;
        input.profile = &profile;
        return input;
    }

    float Blend(std::span<const VolumeInput> volumes, const Vector3& camera = ORIGIN, LayerMask mask = {},
                const VolumeProfile* default_profile = nullptr)
    {
        VolumeManager manager;
        manager.SetDefaultProfile(default_profile);
        VolumeStack stack;
        manager.Update(stack, volumes, camera, mask);
        return stack.Get<TestVolumeAll>().float_value.value;
    }
}

TEST_CASE("with no volume the stack holds the C++ defaults")
{
    CHECK(Blend({}) == 1.0f);
}

TEST_CASE("Global volumes blend by weight in priority order, and the later one wins")
{
    const VolumeProfile low = MakeFloatProfile(3.0f);
    const VolumeProfile high = MakeFloatProfile(5.0f);

    // 1 -> lerp(1, 3, 1) = 3 -> lerp(3, 5, 0.5) = 4
    const std::array<VolumeInput, 2> in_order{Global(low, 1.0f, 0.0f, 0), Global(high, 0.5f, 1.0f, 1)};
    CHECK(doctest::Approx(Blend(in_order)).epsilon(TOLERANCE) == 4.0);

    // 配列の順を逆にしても、priority が決める。
    const std::array<VolumeInput, 2> reversed{Global(high, 0.5f, 1.0f, 1), Global(low, 1.0f, 0.0f, 0)};
    CHECK(doctest::Approx(Blend(reversed)).epsilon(TOLERANCE) == 4.0);

    // weight が 0.25 の 1 つだけ: lerp(1, 3, 0.25) = 1.5
    const std::array<VolumeInput, 1> single{Global(low, 0.25f)};
    CHECK(doctest::Approx(Blend(single)).epsilon(TOLERANCE) == 1.5);
}

TEST_CASE("volumes with the same priority are applied in registration order")
{
    VolumeProfile first;
    first.Add<TestVolumeAll>().flag = BoolParameter{true};
    first.Get<TestVolumeAll>().flag.override_state = true;
    VolumeProfile second;
    second.Add<TestVolumeAll>().flag = BoolParameter{false};
    second.Get<TestVolumeAll>().flag.override_state = true;

    const auto flag_after = [](std::span<const VolumeInput> volumes) {
        VolumeManager manager;
        VolumeStack stack;
        manager.Update(stack, volumes, ORIGIN, LayerMask{});
        return stack.Get<TestVolumeAll>().flag.value;
    };

    // 後に登録した方が勝つ。配列の並びには依らない。
    std::array<VolumeInput, 2> volumes{Global(first, 1.0f, 0.0f, 0), Global(second, 1.0f, 0.0f, 1)};
    CHECK_FALSE(flag_after(volumes));
    std::swap(volumes[0], volumes[1]);
    CHECK_FALSE(flag_after(volumes));

    volumes = {Global(first, 1.0f, 0.0f, 1), Global(second, 1.0f, 0.0f, 0)};
    CHECK(flag_after(volumes));
    std::swap(volumes[0], volumes[1]);
    CHECK(flag_after(volumes));
}

TEST_CASE("blendDistance is measured from the camera to the shape")
{
    const VolumeProfile profile = MakeFloatProfile(5.0f);
    const std::array<VolumeInput, 1> volumes{LocalSphere(profile, 1.0f, 2.0f)};

    // 内側（距離 0）: t = 1 -> 5
    CHECK(doctest::Approx(Blend(volumes, {0.0f, 0.0f, 0.5f})).epsilon(TOLERANCE) == 5.0);
    // ブレンド範囲（距離 1、b = 2）: t = 1 - 1 / 4 = 0.75 -> lerp(1, 5, 0.75) = 4
    CHECK(doctest::Approx(Blend(volumes, {0.0f, 0.0f, 2.0f})).epsilon(TOLERANCE) == 4.0);
    // 範囲の端（距離 2）: t = 0 -> 1
    CHECK(doctest::Approx(Blend(volumes, {0.0f, 0.0f, 3.0f})).epsilon(TOLERANCE) == 1.0);
    // 範囲の外（距離 2.5）: 効かない
    CHECK(Blend(volumes, {0.0f, 0.0f, 3.5f}) == 1.0f);
}

TEST_CASE("a Local volume with blendDistance 0 is on inside the shape and off outside")
{
    const VolumeProfile profile = MakeFloatProfile(5.0f);
    VolumeInput input = LocalSphere(profile, 1.0f, 0.0f);
    input.weight = 0.5f;
    const std::array<VolumeInput, 1> volumes{input};

    // 内側: t = weight = 0.5 -> 3
    CHECK(doctest::Approx(Blend(volumes, {0.0f, 0.5f, 0.0f})).epsilon(TOLERANCE) == 3.0);
    CHECK(Blend(volumes, {0.0f, 1.5f, 0.0f}) == 1.0f);
}

TEST_CASE("the distance to a Box counts rotation and scale of the transform")
{
    // ローカルの x 軸がワールドの -z（長さ 2）、y 軸がワールドの y、z 軸がワールドの x。中心は (10, 0, 0)。
    // size 2 なので、半分の長さは z 方向 2、y 方向 1、x 方向 1。
    VolumeInput box;
    box.mode = VolumeMode::Local;
    box.shape = VolumeShape::Box;
    box.size = {2.0f, 2.0f, 2.0f};
    box.local_to_world = DirectX::XMFLOAT4X4{0.0f, 0.0f, -2.0f, 0.0f, 0.0f,  1.0f, 0.0f, 0.0f,
                                             1.0f, 0.0f, 0.0f,  0.0f, 10.0f, 0.0f, 0.0f, 1.0f};

    CHECK(DistanceToVolume(box, {10.0f, 0.0f, 0.0f}) == 0.0f);
    CHECK(DistanceToVolume(box, {10.5f, 0.5f, 1.9f}) == 0.0f);
    // z 方向だけ外: 5 - 2 = 3
    CHECK(doctest::Approx(DistanceToVolume(box, {10.0f, 0.0f, 5.0f})).epsilon(TOLERANCE) == 3.0);
    // x 方向に 3 - 1 = 2、z 方向に 5 - 2 = 3: sqrt(13)
    CHECK(doctest::Approx(DistanceToVolume(box, {13.0f, 0.0f, 5.0f})).epsilon(TOLERANCE) == std::sqrt(13.0));

    // 中心を (0, 0.5, 0) にずらして ローカルの center を使う: ワールドの center は (10, 0, 0) + 0.5 * y 軸
    box.center = {0.0f, 0.5f, 0.0f};
    CHECK(doctest::Approx(DistanceToVolume(box, {10.0f, 3.0f, 0.0f})).epsilon(TOLERANCE) == 1.5);

    const VolumeProfile profile = MakeFloatProfile(5.0f);
    box.center = {};
    box.blend_distance = 4.0f;
    box.profile = &profile;
    const std::array<VolumeInput, 1> volumes{box};
    // 距離 3、b = 4: t = 1 - 9 / 16 = 0.4375 -> 1 + 4 * 0.4375 = 2.75
    CHECK(doctest::Approx(Blend(volumes, {10.0f, 0.0f, 5.0f})).epsilon(TOLERANCE) == 2.75);
}

TEST_CASE("the distance to a Sphere uses the largest scale and the center of the shape")
{
    const VolumeProfile profile = MakeFloatProfile(1.0f);
    VolumeInput sphere = LocalSphere(profile, 1.0f, 1.0f);
    sphere.local_to_world = DirectX::XMFLOAT4X4{1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 3.0f, 0.0f, 0.0f,
                                                0.0f, 0.0f, 2.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f};
    // 半径は 1 * 3。中心から 5 離れた点までは 2。
    CHECK(doctest::Approx(DistanceToVolume(sphere, {0.0f, 0.0f, 5.0f})).epsilon(TOLERANCE) == 2.0);
    CHECK(DistanceToVolume(sphere, {0.0f, 2.9f, 0.0f}) == 0.0f);

    sphere.center = {1.0f, 0.0f, 0.0f};
    sphere.local_to_world = Translation(0.0f, 10.0f, 0.0f);
    // ワールドの中心は (1, 10, 0)。半径 1。(1, 10, 4) までは 3。
    CHECK(doctest::Approx(DistanceToVolume(sphere, {1.0f, 10.0f, 4.0f})).epsilon(TOLERANCE) == 3.0);
}

TEST_CASE("a parameter without override keeps the earlier value")
{
    const VolumeProfile base = MakeFloatProfile(3.0f);
    const VolumeProfile no_override = MakeFloatProfile(7.0f, false);
    const std::array<VolumeInput, 2> volumes{Global(base, 1.0f, 0.0f, 0), Global(no_override, 1.0f, 1.0f, 1)};
    CHECK(doctest::Approx(Blend(volumes)).epsilon(TOLERANCE) == 3.0);

    // override したパラメータだけが変わる。
    VolumeProfile only_flag;
    only_flag.Add<TestVolumeAll>().flag.override_state = true;
    only_flag.Get<TestVolumeAll>().flag.value = true;
    VolumeManager manager;
    VolumeStack stack;
    const std::array<VolumeInput, 1> flag_volume{Global(only_flag)};
    manager.Update(stack, flag_volume, ORIGIN, LayerMask{});
    CHECK(stack.Get<TestVolumeAll>().flag.value);
    CHECK(stack.Get<TestVolumeAll>().float_value.value == 1.0f);
}

TEST_CASE("the camera's Volume Mask and the Layer of the volume pick the volumes")
{
    const VolumeProfile profile = MakeFloatProfile(5.0f);
    VolumeInput input = Global(profile);
    input.layer = 5;
    const std::array<VolumeInput, 1> volumes{input};

    CHECK(doctest::Approx(Blend(volumes, ORIGIN, LayerMask{0xFFFFFFFFu})).epsilon(TOLERANCE) == 5.0);
    CHECK(doctest::Approx(Blend(volumes, ORIGIN, LayerMask{1u << 5})).epsilon(TOLERANCE) == 5.0);
    CHECK(Blend(volumes, ORIGIN, LayerMask{~(1u << 5)}) == 1.0f);
    CHECK(Blend(volumes, ORIGIN, LayerMask{1u}) == 1.0f);

    // 範囲の外の Layer は、どのマスクにも含まれない。
    input.layer = 32;
    const std::array<VolumeInput, 1> outside{input};
    CHECK(Blend(outside, ORIGIN, LayerMask{0xFFFFFFFFu}) == 1.0f);
}

TEST_CASE("a disabled volume, a volume without profile and a volume with weight 0 do nothing")
{
    const VolumeProfile profile = MakeFloatProfile(5.0f);
    VolumeInput disabled = Global(profile);
    disabled.enabled = false;
    VolumeInput no_profile = Global(profile);
    no_profile.profile = nullptr;
    const VolumeInput no_weight = Global(profile, 0.0f);
    const std::array<VolumeInput, 3> volumes{disabled, no_profile, no_weight};
    CHECK(Blend(volumes) == 1.0f);

    // 有効チェックを戻すと効く。
    disabled.enabled = true;
    const std::array<VolumeInput, 1> enabled{disabled};
    CHECK(doctest::Approx(Blend(enabled)).epsilon(TOLERANCE) == 5.0);
}

TEST_CASE("a component whose active is off is skipped")
{
    VolumeProfile profile = MakeFloatProfile(5.0f);
    profile.Get<TestVolumeAll>().active = false;
    const std::array<VolumeInput, 1> volumes{Global(profile)};
    CHECK(Blend(volumes) == 1.0f);
}

TEST_CASE("the Default Profile is applied first, and volumes blend over it")
{
    const VolumeProfile default_profile = MakeFloatProfile(2.0f);
    CHECK(doctest::Approx(Blend({}, ORIGIN, {}, &default_profile)).epsilon(TOLERANCE) == 2.0);

    const VolumeProfile profile = MakeFloatProfile(6.0f);
    const std::array<VolumeInput, 1> volumes{Global(profile, 0.5f)};
    // lerp(2, 6, 0.5) = 4
    CHECK(doctest::Approx(Blend(volumes, ORIGIN, {}, &default_profile)).epsilon(TOLERANCE) == 4.0);
}

TEST_CASE("every parameter type blends by its rule through the stack")
{
    VolumeProfile profile;
    TestVolumeAll& source = profile.Add<TestVolumeAll>();
    source.clamped_value = ClampedFloatParameter{1.5f, 0.0f, 2.0f};
    source.floor_value = MinFloatParameter{5.0f, 1.0f};
    source.tint = ColorParameter{Color{1.0f, 0.0f, 0.5f, 0.0f}, true, true};
    source.flag = BoolParameter{true};
    source.quality = EnumParameter<TestVolumeQuality>{TestVolumeQuality::Low};
    const SDEngine::AssetRef other_mask{*SDEngine::Guid::Parse("22222222222222222222222222222222"), 0};
    source.mask = TextureParameter{other_mask};
    source.center = Vector2Parameter{Vector2{1.5f, 0.5f}};
    source.response.value.keys.push_back(CurveKey{0.0f, 1.0f, 0.0f, 0.0f});
    for (uint32_t index = 0; index < source.GetParameterCount(); ++index)
    {
        source.GetParameter(index).override_state = true;
    }

    VolumeManager manager;
    VolumeStack stack;
    const std::array<VolumeInput, 1> volumes{Global(profile, 0.25f)};
    manager.Update(stack, volumes, ORIGIN, LayerMask{});
    const TestVolumeAll& result = stack.Get<TestVolumeAll>();

    // 既定値 0.5 -> 1.5、weight 0.25: 0.5 + 1.0 * 0.25 = 0.75
    CHECK(doctest::Approx(result.clamped_value.value).epsilon(TOLERANCE) == 0.75);
    // 3 -> 5: 3 + 2 * 0.25 = 3.5
    CHECK(doctest::Approx(result.floor_value.value).epsilon(TOLERANCE) == 3.5);
    // (0.1, 0.2, 0.3, 1) -> (1, 0, 0.5, 0)
    CHECK(doctest::Approx(result.tint.value.r).epsilon(TOLERANCE) == 0.325);
    CHECK(doctest::Approx(result.tint.value.g).epsilon(TOLERANCE) == 0.15);
    CHECK(doctest::Approx(result.tint.value.b).epsilon(TOLERANCE) == 0.35);
    CHECK(doctest::Approx(result.tint.value.a).epsilon(TOLERANCE) == 0.75);
    // 置き換え（t > 0）
    CHECK(result.flag.value);
    CHECK(result.quality.value == TestVolumeQuality::Low);
    CHECK(result.mask.value == other_mask);
    CHECK(result.response.value == source.response.value);
    // (0.5, 0.5) -> (1.5, 0.5): x は 0.5 + 1.0 * 0.25 = 0.75
    CHECK(doctest::Approx(result.center.value.x).epsilon(TOLERANCE) == 0.75);
    CHECK(doctest::Approx(result.center.value.y).epsilon(TOLERANCE) == 0.5);
    // 型ごとに別のコンポーネント。Profile に無い型は既定値のまま。
    CHECK(stack.Get<TestVolumeSecond>().strength.value == 0.0f);
}

TEST_CASE("the stack goes back to the defaults on every update")
{
    const VolumeProfile profile = MakeFloatProfile(5.0f);
    VolumeManager manager;
    VolumeStack stack;
    const std::array<VolumeInput, 1> volumes{Global(profile)};
    manager.Update(stack, volumes, ORIGIN, LayerMask{});
    CHECK(stack.Get<TestVolumeAll>().float_value.value == 5.0f);
    manager.Update(stack, {}, ORIGIN, LayerMask{});
    CHECK(stack.Get<TestVolumeAll>().float_value.value == 1.0f);
    CHECK_FALSE(stack.Get<TestVolumeAll>().float_value.override_state);
}

TEST_CASE("blending a Curve override does not allocate on the heap after the first update")
{
    VolumeProfile profile;
    TestVolumeAll& source = profile.Add<TestVolumeAll>();
    for (const float time : {0.0f, 0.25f, 0.5f, 1.0f})
    {
        source.response.value.keys.push_back(CurveKey{time, time, 0.0f, 0.0f});
    }
    for (uint32_t index = 0; index < source.GetParameterCount(); ++index)
    {
        source.GetParameter(index).override_state = true;
    }

    // 値で返す補間ならこの Curve で確保が数えられることを先に確かめる（数え方が効いていないと、下の検査が空振りする）。
    const uint64_t before_copy = SDEngine::Tests::GetThreadAllocationCount();
    const Curve copied = InterpolateValue(Curve{}, source.response.value, 1.0f);
    REQUIRE(SDEngine::Tests::GetThreadAllocationCount() > before_copy);
    REQUIRE(copied == source.response.value);

    VolumeManager manager;
    VolumeStack stack;
    const std::array<VolumeInput, 1> volumes{Global(profile, 0.5f)};
    manager.Update(stack, volumes, ORIGIN, LayerMask{});

    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    for (uint32_t frame = 0; frame < 100; ++frame)
    {
        manager.Update(stack, volumes, ORIGIN, LayerMask{});
    }
    CHECK(SDEngine::Tests::GetThreadAllocationCount() == before);
    CHECK(stack.Get<TestVolumeAll>().response.value == source.response.value);
}

TEST_CASE("VolumeProfile holds one component per type, in the order they were added")
{
    VolumeProfile profile;
    CHECK_FALSE(profile.Has<TestVolumeAll>());
    profile.Add<TestVolumeSecond>();
    profile.Add<TestVolumeAll>();
    REQUIRE(profile.GetComponents().size() == 2);
    CHECK(profile.GetComponents()[0]->GetInfo().type_name == "TestVolumeSecond");
    CHECK(profile.Has<TestVolumeAll>());
    profile.Remove<TestVolumeSecond>();
    REQUIRE(profile.GetComponents().size() == 1);
    CHECK(profile.GetComponents()[0]->GetInfo().type_name == "TestVolumeAll");
    profile.Remove<TestVolumeSecond>();
    CHECK(profile.GetComponents().size() == 1);
}
