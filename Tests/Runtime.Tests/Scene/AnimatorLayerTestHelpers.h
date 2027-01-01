#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <string>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "Scene/AnimatorControllerTestHelpers.h"

// レイヤーのテストが共用する、1 本の骨を決まった角度に回すクリップと、上のレイヤーの組み立て。
namespace SDEngine::Tests::AnimatorTesting
{
    inline constexpr const char* ARM = "leftUpperArm";
    inline constexpr const char* OTHER_ARM = "rightUpperArm";

    // 左の上腕を degrees 度にした、動かないクリップ。AddAngles で入口に足す。
    inline AssetRef U(uint32_t degrees)
    {
        return {TestGuid(5000 + degrees), 0};
    }

    // 右の上腕だけを 90 度にした、動かないクリップ。
    inline const AssetRef OTHER_BONE_REF{TestGuid(5500), 0};

    // 左の上腕が、時刻 0 で 0 度、0.5 秒から 1 秒まで degrees 度。
    inline AssetRef Step(uint32_t degrees)
    {
        return {TestGuid(5600 + degrees), 0};
    }

    inline Float4 AroundX(double degrees)
    {
        const double half = degrees * std::numbers::pi / 360.0;
        return {static_cast<float>(std::sin(half)), 0.0f, 0.0f, static_cast<float>(std::cos(half))};
    }

    inline void AddAngles(ControllerFixture& f)
    {
        for (const uint32_t degrees : {0u, 20u, 40u, 80u, 100u})
        {
            f.controllers.AddClip(U(degrees), MakeConstantClip({{ARM, AroundX(degrees)}}));
        }
        f.controllers.AddClip(OTHER_BONE_REF, MakeConstantClip({{OTHER_ARM, AroundX(90.0)}}));
        for (const uint32_t degrees : {50u, 120u})
        {
            Asset::AnimationClip clip = MakeConstantClip({{ARM, AroundX(degrees)}});
            clip.tracks[0].rotation_keys = {{0.0f, AroundX(0.0)}, {0.5f, AroundX(degrees)}, {1.0f, AroundX(degrees)}};
            f.controllers.AddClip(Step(degrees), std::move(clip));
        }
    }

    inline const HumanoidBoneRest& Rest(const std::string& bone)
    {
        const HumanoidBoneRest* rest = Provider().rest.Find(bone);
        REQUIRE(rest != nullptr);
        return *rest;
    }

    inline Entity BoneEntity(ControllerFixture& f, const std::string& bone)
    {
        return *f.scene.FindEntity(f.nodes[Rest(bone).node]);
    }

    // 2 つの回転の間の角度。内積の acos は、小さい角で誤差が大きいので使わない。
    template <typename A, typename B> double AngleDegrees(const A& a, const B& b)
    {
        const std::array<double, 4> p = {a.x, a.y, a.z, a.w};
        const std::array<double, 4> q = {b.x, b.y, b.z, b.w};
        double difference = 0.0;
        double sum = 0.0;
        for (size_t i = 0; i < p.size(); ++i)
        {
            difference += (p[i] - q[i]) * (p[i] - q[i]);
            sum += (p[i] + q[i]) * (p[i] + q[i]);
        }
        // q と -q は同じ回転。
        return 4.0 * std::atan2(std::sqrt(std::min(difference, sum)), std::sqrt(std::max(difference, sum))) * 180.0 /
               std::numbers::pi;
    }

    // 左の上腕の、0 度の姿勢からの角度。
    inline double ArmDegrees(ControllerFixture& f)
    {
        return AngleDegrees(RetargetRotation(Rest(ARM), AroundX(0.0)),
                            BoneEntity(f, ARM).Read<Transform>().local_rotation);
    }

    // 初めの更新より前に呼ぶ。
    inline void StartArmAt(ControllerFixture& f, double degrees)
    {
        const Float4 start = RetargetRotation(Rest(ARM), AroundX(degrees));
        BoneEntity(f, ARM).Get<Transform>().local_rotation = {start.x, start.y, start.z, start.w};
    }

    inline Asset::AnimatorLayerDesc MakeLayer(
        std::vector<Asset::AnimatorStateDesc> states, float weight = 1.0f,
        Asset::AnimatorLayerBlending blending = Asset::AnimatorLayerBlending::Override)
    {
        Asset::AnimatorLayerDesc layer{.name = "Upper", .weight = weight, .blending = blending};
        layer.default_state = states.empty() ? -1 : 0;
        layer.states = std::move(states);
        return layer;
    }

    // Base Layer は、motion の状態が 1 つ。
    inline Asset::AnimatorControllerDesc MakeLayeredController(const AssetRef& motion,
                                                               std::vector<Asset::AnimatorLayerDesc> layers)
    {
        Asset::AnimatorControllerDesc desc = MakeSingleStateController(motion);
        desc.upper_layers = std::move(layers);
        return desc;
    }

    inline AnimatorLayerPlayback& Upper(ControllerFixture& f, size_t index = 0)
    {
        return f.root.Get<AnimatorControllerPlayback>().upper_layers.at(index);
    }
}
